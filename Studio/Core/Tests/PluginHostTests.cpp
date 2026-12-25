#include "Base/File.h"
#include "Edit/History.h"
#include "Host/PluginHost.h"
#include "HostRig.h"
#include "SessionRig.h"
#include "Stage.h"

#include <cstring>

namespace daw::test {
	namespace {
		class HostSong {
		public:
			explicit HostSong(PluginHost::Hooks hooks = {}) : host(std::move(hooks)) {}

			DeviceID Add(OwnerID owner, const std::string& file, const std::string& classID = {}) { return Insert(owner, MakePluginDevice(MakeRef(file, classID))); }
			DeviceID Insert(OwnerID owner, const Ref<Device>& device) {
				song.Apply([&](Draft& draft) { edits::InsertDevice(draft, owner, 1000, device); });
				return device->id;
			}
			void Remove(DeviceID id) {
				song.Apply([&](Draft& draft) { edits::RemoveDevices(draft, {id}); });
			}

			bool Update(f64 wait = 1.0 / 60.0) {
				seconds += wait;
				return host.Update(song.project, seconds);
			}
			void Settle() {
				do
					Update();
				while (host.IsLoading());
				Update();
			}
			std::string DescribeEvents() {
				std::string text;
				for (const auto& [device, event] : host.TakeEvents())
					text += std::format("{}{}", text.empty() ? "" : ", ", event.kind == PluginEvent::Kind::Loaded ? "loaded" : event.kind == PluginEvent::Kind::Params ? "params" : event.kind == PluginEvent::Kind::Edit ? std::format("edit {}={:.2f}", host.Find(device)->FindParam(event.key), event.value) : "other");
				return text;
			}
			void Run(DeviceID id, u32 blocks = 1) {
				for (u32 i = 0; i < blocks; ++i) {
					ProcessContext context;
					context.left = audio[0];
					context.right = audio[1];
					context.frames = kBlockFrames;
					host.Find(id)->Process(context);
				}
			}

			Song song;
			PluginHost host;
			f64 seconds = 10.0;
			f32 audio[2][kBlockFrames] = {};
		};
	}

	TEST(PluginHostTest, LoadsOnePerFrame) {
		HostSong stage;
		const TrackID track = stage.song.AddTrack("Track");
		const DeviceID rack = stage.song.AddDevice(track, "Rack");
		const ChainID chain = stage.song.GetDevice(rack).GetRack()->chains[0]->id;
		const DeviceID inside = stage.Add(chain, VST2("TestVST2"));
		const DeviceID behind = stage.Add(track, "TestVST3.vst3");
		const DeviceID last = stage.Add(stage.song.project->master->id, VST2("Synth"));

		EXPECT_EQ(stage.host.GetState(inside), PluginHost::State::None);
		EXPECT_FALSE(stage.Update());
		EXPECT_EQ(stage.host.GetState(inside), PluginHost::State::Waiting);
		EXPECT_TRUE(stage.Update());
		EXPECT_EQ(stage.host.GetState(inside), PluginHost::State::Running);
		EXPECT_EQ(stage.host.GetState(behind), PluginHost::State::Waiting);
		EXPECT_EQ(stage.host.Find(behind), nullptr);
		EXPECT_EQ(stage.host.GetProcessor(stage.song.GetDevice(behind)), nullptr);
		EXPECT_TRUE(stage.host.IsLoading());
		EXPECT_TRUE(stage.Update());
		EXPECT_NE(stage.host.GetProcessor(stage.song.GetDevice(behind)), nullptr);
		EXPECT_TRUE(stage.Update());
		EXPECT_EQ(stage.host.GetState(last), PluginHost::State::Running);
		EXPECT_FALSE(stage.host.IsLoading());
		EXPECT_FALSE(stage.Update());
		EXPECT_EQ(stage.DescribeEvents(), "loaded, loaded, loaded");
		EXPECT_EQ(stage.host.GetState(rack), PluginHost::State::None);
	}

	TEST(PluginHostTest, ShowsNewPluginsBeforeLoad) {
		HostSong stage;
		const TrackID track = stage.song.AddTrack();
		const DeviceID first = stage.Add(track, VST2("TestVST2"));
		stage.Update();
		const Ref<Device> second = MakePluginDevice(MakeRef("TestVST3.vst3"));
		stage.song.Apply([&](Draft& draft) { edits::InsertDevice(draft, track, 0, second); });
		stage.Update();
		EXPECT_EQ(stage.host.GetState(first), PluginHost::State::Running);
		EXPECT_EQ(stage.host.GetState(second->id), PluginHost::State::Waiting);
		stage.Update();
		EXPECT_EQ(stage.host.GetState(second->id), PluginHost::State::Running);
	}

	TEST(PluginHostTest, LoadsAllForRender) {
		HostSong stage;
		const TrackID track = stage.song.AddTrack();
		const DeviceID first = stage.Add(track, VST2("TestVST2"));
		const DeviceID second = stage.Add(track, "TestVST3.vst3");
		stage.host.Prepare(96000.0, true);
		stage.host.LoadAll(stage.song.project);
		EXPECT_FALSE(stage.host.IsLoading());
		ASSERT_NE(stage.host.Find(first), nullptr);
		ASSERT_NE(stage.host.Find(second), nullptr);
		EXPECT_EQ(PluginExports(stage.host.Find(second)->GetRef()).log->sampleRate, 96000.0);
		EXPECT_EQ(PluginExports(stage.host.Find(second)->GetRef()).log->offline, 1);
	}

	TEST(PluginHostTest, ReportsMissingPlugins) {
		PluginHost::Hooks hooks;
		hooks.before = [](const PluginRef& ref) { return ref.path.ends_with(VST2("Synth")) ? Status::Error("not again") : Status(); };
		HostSong stage(std::move(hooks));
		const TrackID track = stage.song.AddTrack();
		const DeviceID missing = stage.Add(track, VST2("Missing"));
		const DeviceID gone = stage.Add(track, "TestVST3.vst3", "0123456789ABCDEF0123456789ABCDEF");
		const DeviceID refused = stage.Add(track, VST2("Synth"));
		const DeviceID fine = stage.Add(track, VST2("TestVST2"));
		stage.Settle();
		EXPECT_EQ(stage.host.GetState(missing), PluginHost::State::Missing);
		EXPECT_FALSE(stage.host.GetError(missing).empty());
		EXPECT_EQ(stage.host.GetState(gone), PluginHost::State::Failed);
		EXPECT_FALSE(stage.host.GetError(gone).empty());
		EXPECT_EQ(stage.host.GetState(refused), PluginHost::State::Failed);
		EXPECT_EQ(stage.host.GetError(refused), "not again");
		EXPECT_EQ(stage.host.GetState(fine), PluginHost::State::Running);
		EXPECT_TRUE(stage.host.GetError(fine).empty());
		EXPECT_FALSE(stage.host.IsLoading());
	}

	TEST(PluginHostTest, FindsMovedPlugin) {
		bool known = false;
		std::vector<std::string> order;
		PluginHost::Hooks hooks;
		hooks.locate = [&](const PluginRef& ref) -> std::optional<PluginRef> {
			EXPECT_EQ(TextPath(ref.path).filename(), VST2("Moved"));
			return known ? std::optional(MakeRef(VST2("TestVST2"))) : std::nullopt;
		};
		hooks.before = [&](const PluginRef& ref) {
			order.push_back(PathText(TextPath(ref.path).filename()));
			return Status();
		};
		hooks.after = [&] { order.push_back("done"); };
		HostSong stage(std::move(hooks));
		const DeviceID device = stage.Add(stage.song.AddTrack(), VST2("Moved"));
		stage.Settle();
		EXPECT_EQ(stage.host.GetState(device), PluginHost::State::Missing);
		EXPECT_TRUE(order.empty());
		EXPECT_EQ(stage.host.GetPath(device), "");
		known = true;
		stage.host.RetryMissing();
		stage.Settle();
		EXPECT_EQ(stage.host.GetState(device), PluginHost::State::Running);
		EXPECT_EQ(TextPath(stage.host.GetPath(device)).filename(), VST2("TestVST2"));
		EXPECT_EQ(order, (std::vector<std::string>{VST2("TestVST2"), "done"}));
		EXPECT_EQ(TextPath(stage.host.Find(device)->GetRef().path).filename(), VST2("TestVST2"));
	}

	TEST(PluginHostTest, TryAgainTrustsFoundPlugin) {
		const PluginRef installed = MakeRef(VST2("TestVST2"));
		SessionRig rig({}, [&](const std::filesystem::path& folder) {
			ScannedFile file;
			file.path = installed.path;
			file.plugins.push_back({installed, {}, {}, {}});
			PluginCatalog catalog;
			catalog.Merge({file});
			ASSERT_TRUE(catalog.Save(folder / "Plugins.json"));
			ASSERT_TRUE(WriteFileAtomic(folder / "Suspects.txt", installed.path + "\n"));
		});
		PluginRef moved = installed;
		moved.path = "D:/Other/" + VST2("TestVST2");
		const DeviceID device = rig.Add(rig.AddTrack(), MakePluginDevice(moved));
		rig.Settle();
		EXPECT_EQ(rig.session.GetPlugins().GetState(device), PluginHost::State::Failed);
		EXPECT_EQ(rig.session.GetPlugins().GetPath(device), installed.path);
		rig.session.RetryPlugin(device);
		rig.Settle();
		EXPECT_EQ(rig.session.GetPlugins().GetState(device), PluginHost::State::Running);
	}

	TEST(PluginHostTest, UndoReusesRunningPlugin) {
		HostSong stage;
		const TrackID track = stage.song.AddTrack();
		const DeviceID device = stage.Add(track, VST2("TestVST2"));
		stage.Settle();
		PluginInstance* instance = stage.host.Find(device);
		instance->SetValue(0, 0.25);
		const Ref<Project> before = stage.song.project;
		stage.Remove(device);
		stage.Update();
		EXPECT_EQ(stage.host.Find(device), nullptr);
		EXPECT_EQ(PluginExports(MakeRef(VST2("TestVST2"))).log->instances, 1);
		stage.song.project = before;
		stage.Update(60.0);
		EXPECT_EQ(stage.host.Find(device), instance);
		EXPECT_FALSE(stage.host.IsLoading());

		stage.Remove(device);
		stage.Update();
		stage.Update(300.0);
		EXPECT_EQ(PluginExports(MakeRef(VST2("TestVST2"))).log->instances, 0);
		stage.song.project = before;
		stage.Settle();
		EXPECT_EQ(stage.host.Find(device)->GetValue(0), 0.25);
	}

	TEST(PluginHostTest, LimitsDeletedPlugins) {
		HostSong stage;
		const TrackID track = stage.song.AddTrack();
		std::vector<DeviceID> devices;
		for (u32 i = 0; i < 12; ++i)
			devices.push_back(stage.Add(track, VST2("TestVST2")));
		stage.Settle();
		const TestPluginLog& log = *PluginExports(MakeRef(VST2("TestVST2"))).log;
		EXPECT_EQ(log.instances, 12);
		for (const DeviceID device : devices) {
			stage.Remove(device);
			stage.Update();
		}
		EXPECT_EQ(log.instances, 8);
		stage.Update(300.0);
		EXPECT_EQ(log.instances, 0);
	}

	TEST(PluginHostTest, SavesCurrentState) {
		HostSong stage;
		const DeviceID device = stage.Add(stage.song.AddTrack(), "TestVST3.vst3");
		stage.Settle();
		const PluginStateCell& cell = *stage.song.GetDevice(device).GetPlugin()->state;
		EXPECT_EQ(cell.latest, nullptr);
		stage.host.Find(device)->SetValue(1000, 0.125);
		stage.Run(device);
		stage.host.Capture(*stage.song.project);
		ASSERT_NE(cell.latest, nullptr);
		f64 value = 0.0;
		std::memcpy(&value, cell.latest->data.data(), sizeof(value));
		EXPECT_EQ(value, 0.125);
		EXPECT_FALSE(cell.latest->controller.empty());
	}

	TEST(PluginHostTest, LoadsReplacedState) {
		HostSong stage;
		const DeviceID device = stage.Add(stage.song.AddTrack(), VST2("TestVST2"));
		stage.Settle();
		stage.host.Find(device)->SetValue(0, 0.75);
		const Ref<Project> before = stage.song.project;
		PluginState state;
		const f32 values[4] = {0.5f, 0.25f, 0.0f, 0.0f};
		state.data.assign((const u8*)values, (const u8*)values + sizeof(values));
		stage.song.Apply([&](Draft& draft) {
			Plugin& plugin = *draft.EditDevice(device)->GetPlugin();
			plugin.state = std::make_shared<PluginStateCell>();
			plugin.state->latest = std::make_shared<const PluginState>(state);
		});
		stage.Update();
		EXPECT_EQ(stage.host.Find(device)->GetValue(0), 0.5);
		stage.song.project = before;
		stage.Update();
		EXPECT_EQ(stage.host.Find(device)->GetValue(0), 0.75);
		EXPECT_EQ(PluginExports(MakeRef(VST2("TestVST2"))).log->instances, 1);
	}

	TEST(PluginHostTest, CaptureLeavesNewState) {
		HostSong stage;
		const DeviceID device = stage.Add(stage.song.AddTrack(), VST2("TestVST2"));
		stage.Settle();
		auto state = std::make_shared<PluginState>();
		state->data.resize(4 * sizeof(f32));
		stage.song.Apply([&](Draft& draft) { draft.EditDevice(device)->GetPlugin()->state = std::make_shared<PluginStateCell>(PluginStateCell{state}); });
		stage.host.Capture(*stage.song.project);
		EXPECT_EQ(stage.song.GetDevice(device).GetPlugin()->state->latest, state);
		stage.Update();
		EXPECT_EQ(stage.host.Find(device)->GetValue(0), 0.0);
	}

	HIDDEN_TEST(PluginHostTest, RefusedStateStays) {
		HostSong stage;
		auto device = std::make_shared<Device>(*MakePluginDevice(MakeRef("TestVST3.vst3")));
		auto state = std::make_shared<PluginState>();
		state->data.resize(24);
		device->GetPlugin()->state->latest = state;
		const DeviceID id = stage.Insert(stage.song.AddTrack(), device);
		stage.Settle();
		EXPECT_EQ(stage.host.GetState(id), PluginHost::State::Running);
		EXPECT_FALSE(stage.host.GetError(id).empty());
		const PluginStateCell& cell = *stage.song.GetDevice(id).GetPlugin()->state;
		stage.host.Capture(*stage.song.project);
		EXPECT_EQ(cell.latest, state);
		const Ref<Project> before = stage.song.project;
		stage.Remove(id);
		stage.Update();
		EXPECT_EQ(cell.latest, state);

		stage.song.project = before;
		stage.Update();
		ASSERT_TRUE(stage.host.Find(id)->OpenEditor({}));
		PluginExports(MakeRef("TestVST3.vst3")).act(TestPluginAct::Edit, 1, 0.25);
		stage.Update();
		stage.host.Capture(*stage.song.project);
		EXPECT_NE(cell.latest, state);
	}

	TEST(PluginHostTest, SidechainFollowsSource) {
		HostSong stage;
		const TrackID kick = stage.song.AddTrack("Kick");
		const DeviceID device = stage.Add(stage.song.AddTrack("Bass"), "TestVST3.vst3");
		stage.Settle();
		const TestPluginLog& log = *PluginExports(MakeRef("TestVST3.vst3")).log;
		EXPECT_EQ(log.sideActive, 0);
		const Ref<Project> before = stage.song.project;
		stage.song.Apply([&](Draft& draft) { edits::SetSidechainSource(draft, device, kick); });
		stage.Update();
		EXPECT_EQ(log.sideActive, 1);
		HostSong other;
		other.song.project = stage.song.project;
		stage.host.Clear();
		other.Settle();
		EXPECT_EQ(log.sideActive, 1);
		other.song.project = before;
		other.Update();
		EXPECT_EQ(log.sideActive, 0);
	}

	TEST(PluginHostTest, FindsDevicesTakingNotes) {
		HostSong stage;
		const TrackID keys = stage.song.AddTrack();
		const TrackID sound = stage.song.AddTrack();
		stage.Add(keys, "TestVST3.vst3");
		stage.Add(sound, VST2("TestVST2"));
		EXPECT_FALSE(stage.host.TakesNotes(stage.song.GetTrack(keys).devices));
		stage.Settle();
		EXPECT_TRUE(stage.host.TakesNotes(stage.song.GetTrack(keys).devices));
		EXPECT_FALSE(stage.host.TakesNotes(stage.song.GetTrack(sound).devices));
	}

	HIDDEN_TEST(PluginHostTest, WindowsShowDrivenValues) {
		HostSong stage;
		const DeviceID device = stage.Add(stage.song.AddTrack(), "TestVST3.vst3");
		stage.Settle();
		stage.DescribeEvents();
		PluginInstance& instance = *stage.host.Find(device);
		ASSERT_TRUE(instance.OpenEditor({}));
		stage.host.Show(device, 1001, 0.3);
		EXPECT_EQ(instance.GetValue(1), 0.3);
		instance.Show(1, 0.9);
		stage.host.Show(device, 1001, 0.3);
		EXPECT_EQ(instance.GetValue(1), 0.9);
		const PluginExports exports(instance.GetRef());
		exports.act(TestPluginAct::Edit, 1, 0.6);
		stage.Update();
		EXPECT_EQ(stage.DescribeEvents(), "edit 1=0.60");
		instance.Show(1, 0.65);
		stage.host.Show(device, 1001, 0.6);
		EXPECT_EQ(instance.GetValue(1), 0.65);
		exports.act(TestPluginAct::LoadPreset, 0, 0.1);
		stage.Update();
		stage.host.Show(device, 1001, 0.6);
		EXPECT_EQ(instance.GetValue(1), 0.1);
		stage.host.Forget(device, 1);
		stage.host.Show(device, 1001, 0.6);
		EXPECT_EQ(instance.GetValue(1), 0.6);
		stage.host.Show(device, 5, 0.6);
		stage.host.Show(DeviceID::New(), 1001, 0.6);
	}

	TEST(PluginHostTest, CleansSleepingPluginsOnce) {
		HostSong stage;
		const TrackID track = stage.song.AddTrack();
		const DeviceID device = stage.Add(track, VST2("TestVST2"));
		stage.Settle();
		const TestPluginLog& log = *PluginExports(MakeRef(VST2("TestVST2"))).log;
		EXPECT_EQ(log.starts, 1);
		stage.Update(5.0);
		EXPECT_EQ(log.starts, 1);
		stage.Run(device);
		stage.Update();
		stage.Update(0.3);
		EXPECT_EQ(log.starts, 1);
		stage.Update(0.3);
		EXPECT_EQ(log.starts, 2);
		stage.Update(5.0);
		EXPECT_EQ(log.starts, 2);
		stage.Run(device);
		stage.Update();
		stage.host.Silence();
		stage.host.Silence();
		EXPECT_EQ(log.starts, 3);
	}

	TEST(PluginHostTest, SlowExportsDontRestartPlugins) {
		HostSong stage;
		const DeviceID device = stage.Add(stage.song.AddTrack(), VST2("TestVST2"));
		stage.Settle();
		stage.host.Prepare(48000.0, true);
		const TestPluginLog& log = *PluginExports(MakeRef(VST2("TestVST2"))).log;
		const i32 before = log.starts;
		stage.Run(device);
		stage.Update();
		stage.Update(5.0);
		stage.host.Silence();
		EXPECT_EQ(log.starts, before);
		stage.host.Prepare(48000.0, false);
		EXPECT_EQ(log.starts, before + 1);
	}

	TEST(PluginHostTest, WindowsOfDeletedDevicesClose) {
		RunHidden([] {
			HostSong stage;
			const TrackID track = stage.song.AddTrack();
			const DeviceID device = stage.Add(track, VST2("TestVST2"));
			stage.Settle();
			EditorOptions options;
			options.position = std::array<i32, 2>{60, 70};
			ASSERT_TRUE(stage.host.Find(device)->OpenEditor(options));
			const Ref<Project> before = stage.song.project;
			stage.Remove(device);
			stage.Update();
			const TestPluginLog& log = *PluginExports(MakeRef(VST2("TestVST2"))).log;
			EXPECT_EQ(log.editorsClosed, 1);
			stage.song.project = before;
			stage.Update();
			ASSERT_TRUE(stage.host.Find(device)->OpenEditor({}));
			EXPECT_EQ(stage.host.Find(device)->GetWindow()->GetPosition(), (std::array<i32, 2>{60, 70}));
		});
	}
}
