#include "SessionRig.h"

#include "Base/File.h"
#include "Devices/DeviceParams.h"
#include "Media/Decoder.h"

namespace daw::test {
	namespace {
		constexpr f64 kClose = 1e-6;
	}

	TEST(ControlsTest, ReadsAllParameterKinds) {
		SessionRig rig;
		const TrackID track = rig.AddTrack("Bass");
		const DeviceID limiter = rig.AddDevice(track, "Limiter");
		const DeviceID plugin = rig.AddPlugin(track, "TestVST3.vst3");
		const DeviceID older = rig.AddPlugin(track, VST2("TestVST2"));
		const DeviceID gone = rig.AddPlugin(track, VST2("Missing"));
		rig.Settle();
		const Controls& controls = rig.session.GetControls();
		const ParamRef volume = {track, (ParamKey)MixerParam::Volume, {}};
		EXPECT_EQ(controls.Describe(volume), "Bass: Volume");
		EXPECT_EQ(controls.Format(volume, -6.0), "-6.0 dB");
		EXPECT_EQ(controls.Parse(volume, "-3"), -3.0);
		EXPECT_EQ(controls.Describe({limiter, 0, {}}), "Limiter: " + FindDeviceType("Limiter")->params[0].GetLabel());

		EXPECT_EQ(controls.Describe(rig.GetParam(plugin, 1)), "Test Effect: Tone");
		EXPECT_EQ(controls.GetSpec(rig.GetParam(plugin, 1))->initial, 0.5);
		EXPECT_EQ(controls.GetValue(rig.GetParam(plugin, 1)), 0.5);
		EXPECT_EQ(controls.Format(rig.GetParam(plugin, 0), 0.25), "25.0 %");
		EXPECT_NEAR(controls.Parse(rig.GetParam(plugin, 0), "30").value_or(-1.0), 0.3, kClose);
		EXPECT_FALSE(controls.Parse(rig.GetParam(plugin, 0), "loud").has_value());
		EXPECT_FALSE(controls.GetSpec(rig.GetParam(plugin, 4))->automatable);
		EXPECT_EQ(controls.Format(rig.GetParam(older, 1), 0.25), "25.0 %");
		EXPECT_EQ(controls.Describe({gone, 3, "Cutoff"}), "Missing: Cutoff");
		EXPECT_TRUE(controls.GetSpec({gone, 3, "Cutoff"}).has_value());
		EXPECT_FALSE(controls.GetSpec({plugin, 3, "Cutoff"}).has_value());
		EXPECT_FALSE(controls.GetSpec({DeviceID{12345}, 0, {}}).has_value());
	}

	TEST(ControlsTest, ListsParameters) {
		SessionRig rig;
		const TrackID track = rig.AddTrack("Bass");
		const DeviceID limiter = rig.AddDevice(track, "Limiter");
		const DeviceID rack = rig.AddDevice(track, "Rack");
		const DeviceID plugin = rig.AddPlugin(track, "TestVST3.vst3");
		const DeviceID gone = rig.AddPlugin(track, VST2("Missing"));
		rig.Settle();
		const Controls& controls = rig.session.GetControls();
		const auto describe = [&](OwnerID owner) {
			std::string text;
			for (const ParamRef& param : controls.List(owner))
				text += controls.GetName(param) + "|";
			return text;
		};
		EXPECT_EQ(describe(track), "Volume|Pan|");
		EXPECT_EQ(describe(rig.Get().master->id), "Volume|Pan|BPM|");
		EXPECT_EQ(controls.List(limiter).size(), FindDeviceType("Limiter")->params.size());
		EXPECT_EQ(describe(plugin), "Gain|Tone|Side|Wheel|");
		EXPECT_EQ(describe(gone), "");
		rig.session.GetDocument().Apply("Test", [&](Draft& draft) {
			Rack& edited = *draft.EditDevice(rack)->GetRack();
			edited.macroCount = 2;
			edited.macros[1].title = "Bite";
		});
		EXPECT_EQ(describe(rack), "Macro 1|Bite|");
		EXPECT_EQ(controls.List(rig.session.GetDocument().Get().tracks[0]->devices[1]->GetRack()->chains[0]->id).size(), 2u);
	}

	HIDDEN_TEST(ControlsTest, WheelIsOneStep) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID device = rig.AddPlugin(track, VST2("TestVST2"));
		rig.Settle();
		Controls& controls = rig.session.GetControls();
		const ParamRef volume = {track, (ParamKey)MixerParam::Volume, {}};
		const usize step = rig.GetStep();
		for (const f64 value : {-1.0, -2.0, -3.0})
			EXPECT_TRUE(controls.Set(volume, value, true));
		EXPECT_EQ(rig.GetStep(), step + 1);
		EXPECT_EQ(controls.GetLastEdited(), volume);
		for (const f64 value : {0.6, 0.7})
			controls.Set(rig.GetParam(device, 1), value, true);
		EXPECT_EQ(rig.GetStep(), step + 2);
		controls.Set(volume, -9.0);
		controls.Set(volume, -10.0);
		EXPECT_EQ(rig.GetStep(), step + 4);
		EXPECT_TRUE(controls.Reset(volume));
		EXPECT_EQ(controls.GetValue(volume), 0.0);
		EXPECT_TRUE(controls.Reset(rig.GetParam(device, 1)));
		EXPECT_EQ(controls.GetValue(rig.GetParam(device, 1)), 0.5);

		rig.Do(device, TestPluginAct::Edit, 2, 0.1);
		rig.Tick();
		EXPECT_EQ(controls.GetLastEdited(), rig.GetParam(device, 2));
	}

	TEST(ControlsTest, MultiDragIsOneStep) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID rack = rig.AddDevice(track, "Rack");
		const DeviceID device = rig.AddDevice(find::DeviceByID(rig.Get(), rack).device->GetRack()->chains.front()->id, "Limiter");
		const ParamRef gain = {device, limiter::Gain, {}};
		const ParamRef ceiling = {device, limiter::Ceiling, {}};
		Controls& controls = rig.session.GetControls();
		const usize step = rig.GetStep();
		EXPECT_TRUE(controls.Drag(this, "Point", {{gain, 3.0}, {ceiling, -1.0}}));
		EXPECT_TRUE(controls.Drag(this, "Point", {{gain, 6.0}, {ceiling, -2.0}}));
		rig.GetDocument().EndDrag();
		EXPECT_EQ(rig.GetStep(), step + 1);
		EXPECT_EQ(controls.GetValue(gain), 6.0);
		EXPECT_EQ(controls.GetValue(ceiling), -2.0);
		EXPECT_EQ(controls.GetLastEdited(), gain);

		rig.Apply([&](Draft& draft) { edits::MapMacro(draft, rack, 0, gain, 0.0, 24.0, 0.25); });
		rig.Tick(2);
		EXPECT_TRUE(controls.Set("Point", {{gain, 12.0}, {ceiling, -4.0}}));
		EXPECT_EQ(controls.GetValue(gain), 6.0);
		EXPECT_EQ(controls.GetValue(ceiling), -4.0);
		EXPECT_FALSE(controls.Set("Point", {{gain, 12.0}}));
		const usize turned = rig.GetStep();
		for (const f64 value : {-5.0, -6.0})
			controls.Set("Point", {{gain, 12.0}, {ceiling, value}}, true);
		EXPECT_EQ(rig.GetStep(), turned + 1);
	}

	TEST(ControlsTest, DragOverridesAutomation) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const ParamRef volume = {track, (ParamKey)MixerParam::Volume, {}};
		rig.Apply([&](Draft& draft) { edits::AddPoint(draft, volume, 0.0, -20.0); });
		rig.Tick(3);
		Controls& controls = rig.session.GetControls();
		EXPECT_EQ(controls.GetValue(volume), 0.0);
		EXPECT_NEAR(controls.GetLive(volume), -20.0, kClose);
		const i32 owner = 0;
		const usize step = rig.GetStep();
		controls.Drag(&owner, volume, -5.0);
		rig.Tick(2);
		controls.Drag(&owner, volume, -6.0);
		rig.Tick(2);
		EXPECT_NEAR(controls.GetLive(volume), -6.0, kClose);
		rig.GetDocument().EndDrag();
		EXPECT_EQ(rig.GetStep(), step + 1);
	}

	TEST(SessionTest, PauseReturnsToMarker) {
		SessionRig rig;
		rig.Tick();
		rig.session.SetMarker(4.0);
		rig.Tick();
		AudioEngine& engine = rig.session.GetEngine();
		EXPECT_EQ(engine.GetBeat(), 4.0);
		rig.session.TogglePlay();
		EXPECT_TRUE(engine.IsPlaying());
		rig.Tick(30);
		EXPECT_GT(engine.GetBeat(), 4.5);
		rig.session.SetMarker(8.0);
		rig.Tick(2);
		EXPECT_LT(engine.GetBeat(), 7.0);
		rig.session.TogglePlay();
		EXPECT_FALSE(engine.IsPlaying());
		EXPECT_EQ(engine.GetBeat(), 8.0);
		rig.session.Stop();
		EXPECT_EQ(engine.GetBeat(), 0.0);
		rig.session.Play();
		EXPECT_EQ(engine.GetBeat(), 8.0);
	}

	TEST(SessionTest, OpenPutsPlayheadOnMarker) {
		SessionRig rig;
		const std::filesystem::path path = rig.folder / "Marker.msdaw";
		rig.session.SetMarker(8.0);
		ASSERT_TRUE(rig.session.Save(path));
		rig.session.New();
		EXPECT_EQ(rig.session.GetEngine().GetBeat(), 0.0);
		std::vector<std::string> warnings;
		ASSERT_TRUE(rig.session.Open(path, warnings));
		EXPECT_EQ(rig.session.GetEngine().GetBeat(), 8.0);
	}

	TEST(SessionTest, SavesInBackground) {
		SessionRig rig;
		std::vector<Status> results;
		const auto save = [&](const std::filesystem::path& path) { rig.session.SaveInBackground(path, [&](const Status& status) { results.push_back(status); }); };
		const std::filesystem::path path = rig.folder / "Song.msdaw";
		rig.AddTrack("A");
		save(path);
		EXPECT_TRUE(rig.GetDocument().IsModified());
		EXPECT_TRUE(rig.GetDocument().GetPath().empty());
		rig.AddTrack("B");
		rig.session.WaitForDisk();
		ASSERT_EQ(results.size(), 1u);
		EXPECT_TRUE(results[0]);
		EXPECT_EQ(rig.GetDocument().GetPath(), path);
		EXPECT_EQ(rig.GetDocument().GetName(), "Song");
		EXPECT_TRUE(rig.GetDocument().IsModified());
		ProjectFile file;
		ASSERT_TRUE(LoadProject(path, file));
		EXPECT_EQ(file.project->tracks.size(), 1u);
		rig.GetDocument().Undo();
		EXPECT_FALSE(rig.GetDocument().IsModified());

		rig.GetDocument().Redo();
		save(rig.folder / "Missing" / "Other.msdaw");
		rig.session.WaitForDisk();
		ASSERT_EQ(results.size(), 2u);
		EXPECT_FALSE(results[1]);
		EXPECT_EQ(rig.GetDocument().GetPath(), path);
		EXPECT_TRUE(rig.GetDocument().IsModified());
	}

	TEST(SessionTest, OpenWaitsForSave) {
		SessionRig rig;
		const std::filesystem::path path = rig.folder / "Song.msdaw";
		u32 done = 0;
		for (u32 i = 0; i < 20; ++i) {
			rig.AddTrack();
			rig.session.SaveInBackground(path, [&](const Status& status) { done += status.ok; });
		}
		std::vector<std::string> warnings;
		ASSERT_TRUE(rig.session.Open(path, warnings));
		EXPECT_EQ(done, 20u);
		EXPECT_EQ(rig.Get().tracks.size(), 20u);
		EXPECT_FALSE(rig.GetDocument().IsModified());
		rig.AddTrack();
		rig.session.SaveInBackground(path, [&](const Status&) { ++done; });
		rig.session.New();
		EXPECT_EQ(done, 21u);
		EXPECT_TRUE(rig.GetDocument().GetPath().empty());
		EXPECT_FALSE(rig.GetDocument().IsModified());
	}

	TEST(SessionTest, LoopMatchesView) {
		SessionRig rig;
		rig.GetDocument().view.loopEnabled = true;
		rig.GetDocument().view.loopStart = 1.0;
		rig.GetDocument().view.loopEnd = 2.0;
		rig.Tick();
		rig.session.SetMarker(1.0);
		rig.session.Play();
		for (u32 i = 0; i < 180; ++i) {
			rig.Tick();
			EXPECT_LT(rig.session.GetEngine().GetBeat(), 2.0 + kClose);
			EXPECT_GE(rig.session.GetEngine().GetBeat(), 1.0);
		}
	}

	TEST(SessionTest, SecondStopCutsTail) {
		SessionRig rig;
		rig.AddPlugin(rig.AddTrack(), VST2("TestVST2"));
		rig.Settle();
		const TestPluginLog& log = *PluginExports(MakeRef(VST2("TestVST2"))).log;
		rig.session.Play();
		rig.Tick(4);
		const i32 starts = log.starts;
		rig.session.Stop();
		rig.Tick(4);
		EXPECT_EQ(log.starts, starts);
		rig.session.Stop();
		EXPECT_EQ(log.starts, starts + 1);
	}

	HIDDEN_TEST(SessionTest, PluginSoundsSameAfterOpen) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID device = rig.AddPlugin(track, "TestVST3.vst3");
		rig.Settle();
		rig.Let(device, TestPluginAct::Drift, 2, 0.75);
		rig.Do(device, TestPluginAct::Edit, 1, 0.3);
		rig.Tick();
		const std::filesystem::path path = rig.folder / "Song.msdaw";
		ASSERT_TRUE(rig.session.Save(path));
		EXPECT_FALSE(rig.GetDocument().IsModified());

		rig.session.New();
		std::vector<std::string> warnings;
		ASSERT_TRUE(rig.session.Open(path, warnings));
		rig.Settle();
		EXPECT_FALSE(rig.GetDocument().IsModified());
		const DeviceID again = SessionRig::FindPlugin(rig.Get());
		ASSERT_NE(rig.session.GetPlugins().Find(again), nullptr);
		EXPECT_NEAR(rig.GetPlugin(again).GetValue(0), 1.0, kClose);
		EXPECT_NEAR(rig.GetPlugin(again).GetValue(1), 0.3, kClose);
		EXPECT_NEAR(rig.GetPlugin(again).GetValue(2), 0.75, kClose);
		EXPECT_FALSE(rig.session.Open(rig.folder / "Nothing.msdaw", warnings));
		EXPECT_NE(rig.session.GetPlugins().Find(again), nullptr);
	}

	TEST(SessionTest, NewProjectUnloadsPlugins) {
		for (const bool offline : {false, true}) {
			SCOPED_TRACE(offline);
			SessionRig rig;
			rig.session.GetEngine().SetOffline(offline);
			rig.AddPlugin(rig.AddTrack(), VST2("Synth"));
			rig.Settle();
			const TestPluginLog& log = *PluginExports(MakeRef(VST2("Synth"))).log;
			const std::filesystem::path path = rig.folder / "Song.msdaw";
			ASSERT_TRUE(rig.session.Save(path));
			std::vector<std::string> warnings;
			for (u32 i = 0; i < 3; ++i) {
				ASSERT_TRUE(rig.session.Open(path, warnings));
				EXPECT_EQ(log.instances, 0);
				if (!offline) {
					rig.Settle();
					rig.session.Play();
					rig.Tick(10);
				}
				rig.session.LoadEverything();
				Exporter::Settings settings;
				settings.path = rig.folder / "Song.wav";
				settings.end = 1.0;
				ASSERT_TRUE(rig.session.StartExport(settings));
				ASSERT_TRUE(rig.FinishExport().status);
				EXPECT_EQ(log.instances, 1);
			}
			rig.session.New();
			EXPECT_EQ(log.instances, 0);
		}
	}

	TEST(SessionTest, PausedWheelStartsNewStep) {
		SessionRig rig;
		const ParamRef volume = {rig.AddTrack(), (ParamKey)MixerParam::Volume, {}};
		const usize step = rig.GetStep();
		const auto turn = [&](f64 value) {
			rig.session.GetControls().Set(volume, value, true);
			rig.Tick(6);
		};
		turn(-1.0);
		turn(-2.0);
		EXPECT_EQ(rig.GetStep(), step + 1);
		rig.Tick(120);
		turn(-3.0);
		turn(-4.0);
		EXPECT_EQ(rig.GetStep(), step + 2);
		rig.GetDocument().Undo();
		EXPECT_EQ(rig.session.GetControls().GetValue(volume), -2.0);
	}

	TEST(SessionTest, ReplacesMissingFiles) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const std::filesystem::path there = rig.MakeFile("There.wav");
		rig.AddFile(track, 0.0, there);
		rig.AddFile(track, 4.0, rig.folder / "Gone.wav");
		rig.AddFile(track, 8.0, rig.folder / "Gone.wav");
		EXPECT_TRUE(rig.session.IsReadingFiles());
		rig.Settle();
		EXPECT_FALSE(rig.session.IsReadingFiles());
		EXPECT_EQ(rig.session.GetMissingFiles(), std::vector<std::string>{PathText(rig.folder / "Gone.wav")});
		const usize step = rig.GetStep();
		rig.session.RelinkFiles({{PathText(rig.folder / "Gone.wav"), there}});
		EXPECT_EQ(rig.GetStep(), step + 1);
		rig.Settle();
		EXPECT_TRUE(rig.session.GetMissingFiles().empty());
		for (const Ref<Clip>& clip : find::TrackByID(rig.Get(), track)->clips)
			EXPECT_EQ(clip->GetAudio()->path, PathText(there));
	}

	TEST(SessionTest, ReplacedFilesGetTheirLength) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const std::filesystem::path small = rig.MakeFile("Short.wav", 1.0);
		const std::filesystem::path large = rig.MakeFile("Long.wav", 4.0);
		const ClipID clip = rig.AddFile(track, 0.0, small, 1.0);
		const auto getLength = [&] { return find::ClipByID(rig.Get(), clip).clip->GetAudio()->fileLength; };
		rig.Settle();
		rig.session.RelinkFiles({{PathText(small), large}});
		EXPECT_EQ(getLength(), 0.0);
		rig.Settle();
		EXPECT_EQ(getLength(), 4.0);
		rig.GetDocument().Undo();
		EXPECT_EQ(getLength(), 1.0);
		rig.session.RelinkFiles({{PathText(small), large}});
		EXPECT_EQ(getLength(), 4.0);
	}

	TEST(SessionTest, LegacyClipsGetFileLength) {
		SessionRig rig;
		const std::filesystem::path file = rig.MakeFile("Loop.wav", 4.0);
		ASSERT_TRUE(WriteFileAtomic(rig.folder / "Old.msdaw", std::format("PROJECT_BEGIN\nBPM 120\nTRACK_BEGIN\nID 1\nCLIP_BEGIN AUDIO\nSTART 0\nDUR 2\nOFFSET 1\nPATH \"{}\"\nCLIP_END\nTRACK_END\nPROJECT_END\n", PathText(file))));
		std::vector<std::string> warnings;
		ASSERT_TRUE(rig.session.Open(rig.folder / "Old.msdaw", warnings));
		rig.Settle();
		EXPECT_FALSE(rig.session.IsModified());
		const ClipID clip = rig.Get().tracks[0]->clips[0]->id;
		EXPECT_EQ(find::ClipByID(rig.Get(), clip).clip->GetAudio()->fileLength, 4.0);
		rig.Apply([&](Draft& draft) { edits::ReverseClips(draft, {clip}); });
		EXPECT_NEAR(find::ClipByID(rig.Get(), clip).clip->GetAudio()->offset, 2.5, kClose);
	}

	TEST(SessionTest, AutomationSkipsMissingPlugins) {
		SessionRig rig;
		ASSERT_TRUE(WriteFileAtomic(rig.folder / "Old.msdaw", "PROJECT_BEGIN\nTRACK_BEGIN\nID 1\nNAME \"Lead\"\nPROCESSOR VST\nVST_BEGIN\nPATH \"C:\\Nowhere\\Synth.dll\"\nVST_END\nPROCESSOR_END\nPROCESSOR Limiter\nPARAMS_BEGIN\nPARAMS_END\nPROCESSOR_END\nAUTO_BEGIN \"Gain\"\nPT 0 0 0\nPT 4 900 0\nAUTO_END\nAUTO_BEGIN \"Cutoff\"\nPT 0 1 0\nAUTO_END\nTRACK_END\nPROJECT_END\n"));
		std::vector<std::string> warnings;
		ASSERT_TRUE(rig.session.Open(rig.folder / "Old.msdaw", warnings));
		EXPECT_EQ(rig.Get().tracks[0]->unresolved.size(), 2u);
		rig.Settle();
		const Track& track = *rig.Get().tracks[0];
		ASSERT_EQ(track.devices[1]->curves.size(), 1u);
		EXPECT_EQ(track.devices[1]->curves[0]->points[1].value, 24.0);
		ASSERT_EQ(track.unresolved.size(), 1u);
		EXPECT_EQ(track.unresolved[0]->name, "Cutoff");
		EXPECT_FALSE(rig.session.IsModified());
	}

	HIDDEN_TEST(SessionTest, PluginGestureHoldsUpNothing) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID device = rig.AddPlugin(track, VST2("TestVST2"));
		rig.Settle();
		rig.session.GetImport().Add({rig.MakeFile("Kick.wav")}, track, 0.0);
		rig.session.GetBackground().Drain();
		rig.Do(device, TestPluginAct::Begin, 1);
		f64 value = 0.0;
		const auto turn = [&](u32 pictures) {
			for (u32 i = 0; i < pictures; ++i) {
				value = value < 0.9 ? value + 0.01 : 0.0;
				rig.Let(device, TestPluginAct::Edit, 1, value);
				rig.Tick();
				EXPECT_EQ(rig.GetDocument().GetDragOwner(), &rig.session.GetPluginEdits());
			}
		};
		turn(1);
		EXPECT_FALSE(rig.session.IsDragging());
		turn(3);
		EXPECT_FALSE(rig.session.GetImport().IsBusy());
		EXPECT_EQ(find::TrackByID(rig.Get(), track)->clips.size(), 1u);
		rig.seconds += Recovery::kInterval;
		turn(4);
		rig.session.GetBackground().Drain();
		EXPECT_FALSE(std::filesystem::is_empty(rig.folder / "Recovery"));
	}

	TEST(SessionTest, FilePlaysOnceLoaded) {
		SessionRig rig;
		rig.AddFile(rig.AddTrack(), 0.0, rig.MakeFile("Tone.wav", 2.0), 2.0);
		rig.session.Play();
		rig.Tick(2);
		rig.session.GetBackground().Drain();
		rig.Tick(4);
		EXPECT_GT(rig.peak, 0.3);
	}

	TEST(SessionTest, PreviewDoesntChangeDocument) {
		SessionRig rig;
		FilePreview& preview = rig.session.GetPreview();
		const std::filesystem::path first = rig.MakeFile("First.wav", 0.5);
		const std::filesystem::path second = rig.MakeFile("Second.wav", 0.1);
		preview.Play(first);
		EXPECT_EQ(preview.GetFile(), first);
		rig.Tick();
		EXPECT_EQ(preview.GetFile(), first);
		rig.session.GetBackground().Drain();
		rig.Tick(4);
		EXPECT_GT(rig.peak, 0.3);
		EXPECT_EQ(rig.GetDocument().GetHistory().GetIndex(), 0u);

		preview.Play(first);
		preview.Play(second);
		rig.session.GetBackground().Drain();
		rig.Tick();
		EXPECT_EQ(preview.GetFile(), second);
		rig.Tick(20);
		EXPECT_TRUE(preview.GetFile().empty());

		preview.Play(first);
		preview.Stop();
		rig.session.GetBackground().Drain();
		rig.Tick(4);
		EXPECT_EQ(rig.session.GetEngine().GetPreview().GetSample(), nullptr);

		preview.Play(rig.folder / "Gone.wav");
		rig.session.GetBackground().Drain();
		EXPECT_TRUE(preview.GetFile().empty());
		EXPECT_FALSE(preview.TakeError().empty());
		EXPECT_TRUE(preview.TakeError().empty());
	}

	TEST(SessionTest, AnalyzersRunUnseen) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		rig.AddFile(track, 0.0, rig.MakeFile("Tone.wav", 4.0), 4.0);
		const DeviceID analyzer = rig.AddDevice(track, "Analyzer");
		EXPECT_EQ(rig.session.GetReadouts().Find(analyzer), nullptr);
		rig.Settle();
		rig.session.Play();
		rig.Tick(150);
		const AnalyzerReadout* readout = rig.session.GetReadouts().Find(analyzer);
		ASSERT_NE(readout, nullptr);
		EXPECT_NEAR(readout->GetIntegrated(), -6.0f, 1.0f);
		rig.AddTrack();
		rig.Tick();
		EXPECT_EQ(rig.session.GetReadouts().Find(analyzer), readout);
		rig.Apply([&](Draft& draft) { edits::RemoveDevices(draft, {analyzer}); });
		rig.Tick();
		EXPECT_EQ(rig.session.GetReadouts().Find(analyzer), nullptr);
	}

	TEST(SessionTest, PluginWindowTitles) {
		RunHidden([] {
			SessionRig rig;
			const TrackID track = rig.AddTrack("Lead");
			const DeviceID device = rig.AddPlugin(track, VST2("TestVST2"));
			const DeviceID gone = rig.AddPlugin(track, VST2("Missing"));
			EXPECT_FALSE(rig.session.OpenEditor(device));
			rig.Settle();
			ASSERT_TRUE(rig.session.OpenEditor(device));
			EXPECT_EQ(GetWindowTitle(rig.GetPlugin(device).GetWindow()->GetHandle()), "Test Effect (Lead)");
			rig.session.CloseEditor(device);
			EXPECT_FALSE(rig.GetPlugin(device).IsEditorOpen());
			const Status missing = rig.session.OpenEditor(gone);
			EXPECT_FALSE(missing);
			EXPECT_FALSE(missing.message.empty());
			EXPECT_FALSE(rig.session.OpenEditor(DeviceID{777}));
		});
	}

	TEST(SessionTest, ExportLoadsPlugins) {
		SessionRig rig;
		rig.AddFile(rig.AddTrack(), 0.0, rig.MakeFile("Tone.wav"));
		const TrackID synth = rig.AddTrack("Synth");
		rig.AddPlugin(synth, VST2("Synth"));
		rig.Apply([&](Draft& draft) { edits::AddMIDIClip(draft, synth, 2.0, 1.0, "Clip", {MakeNote(0.0)}); });
		Exporter::Settings settings;
		settings.path = rig.folder / "Song.wav";
		settings.format = WaveFormat::Float32;
		settings.end = 4.0;
		ASSERT_TRUE(rig.session.StartExport(settings));
		EXPECT_TRUE(rig.session.IsExporting());
		EXPECT_FALSE(rig.session.StartExport(settings));
		const Session::ExportResult result = rig.FinishExport();
		EXPECT_TRUE(result.status) << result.status.message;
		EXPECT_FALSE(rig.session.IsExporting());
		EXPECT_EQ(result.path, settings.path);
		EXPECT_FALSE(result.track);
		Sample sample;
		ASSERT_TRUE(LoadSample(settings.path, sample));
		EXPECT_EQ(sample.left.size(), 96000u);
		EXPECT_NEAR(GetPeak(sample.left), 0.5, 0.01);
		EXPECT_NEAR(result.peak, GetPeak(sample.left), 1e-4);
		EXPECT_NEAR(sample.left[54000], 0.05, 0.001);
	}

	TEST(SessionTest, ExportReportsLoudness) {
		SessionRig rig;
		rig.AddFile(rig.AddTrack(), 0.0, rig.MakeFile("Tone.wav", 3.0), 3.0);
		Exporter::Settings settings;
		settings.path = rig.folder / "Song.wav";
		settings.end = 4.0;
		ASSERT_TRUE(rig.session.StartExport(settings));
		Session::ExportResult result = rig.FinishExport();
		ASSERT_TRUE(result.status);
		EXPECT_NEAR(result.seconds, 2.0, 1e-9);
		EXPECT_NEAR(result.peak, 0.5, 0.001);
		EXPECT_NEAR(result.loudness, -6.6, 0.4);

		settings.start = 100.0;
		settings.end = 104.0;
		ASSERT_TRUE(rig.session.StartExport(settings));
		result = rig.FinishExport();
		EXPECT_EQ(result.loudness, dsp::kNoLoudness);
	}

	TEST(SessionTest, ExportsAreIdentical) {
		for (const bool offline : {false, true}) {
			for (const std::string& file : {VST2("Synth"), std::string("TestVST3.vst3")}) {
				SCOPED_TRACE(std::format("{} {}", file, offline));
				SessionRig rig;
				rig.session.GetEngine().SetOffline(offline);
				const TrackID track = rig.AddTrack();
				rig.AddPlugin(track, file, file[0] == 'T' ? kSynthID : "");
				rig.Apply([&](Draft& draft) { edits::AddMIDIClip(draft, track, 0.0, 4.0, "Clip", {MakeNote(0.0, 4.0)}); });
				Exporter::Settings settings;
				settings.path = rig.folder / "Song.wav";
				settings.format = WaveFormat::Float32;
				settings.end = 1.0;
				std::vector<f32> first;
				for (u32 i = 0; i < 3; ++i) {
					ASSERT_TRUE(rig.session.StartExport(settings));
					ASSERT_TRUE(rig.FinishExport().status);
					Sample sample;
					ASSERT_TRUE(LoadSample(settings.path, sample));
					EXPECT_NEAR(sample.left[12000], 0.05f, 0.0001f) << i;
					if (i == 0)
						first = sample.left;
					EXPECT_EQ(sample.left, first) << i;
				}
			}
		}
	}

	TEST(SessionTest, ExportWaitsForPlugins) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID plugin = rig.AddPlugin(track, VST2("TestVST2"));
		rig.Settle();
		rig.Let(plugin, TestPluginAct::Thump, 0, 0.5);
		rig.AddFile(track, 1.0, rig.MakeFile("Tone.wav"));
		Exporter::Settings settings;
		settings.path = rig.folder / "Song.wav";
		settings.format = WaveFormat::Float32;
		settings.end = 2.0;
		for (u32 i = 0; i < 2; ++i) {
			ASSERT_TRUE(rig.session.StartExport(settings));
			ASSERT_TRUE(rig.FinishExport().status);
			Sample sample;
			ASSERT_TRUE(LoadSample(settings.path, sample));
			const auto song = sample.left.begin() + 24000;
			EXPECT_LT(std::abs(*std::max_element(sample.left.begin(), song - 10)), 0.0001f) << i;
			EXPECT_GT(*std::max_element(song, sample.left.end()), 0.1f) << i;
		}
	}

	TEST(SessionTest, CancelsExport) {
		SessionRig rig;
		rig.AddFile(rig.AddTrack(), 0.0, rig.MakeFile("Tone.wav"));
		Exporter::Settings settings;
		settings.path = rig.folder / "Song.wav";
		settings.end = 1000000.0;
		ASSERT_TRUE(rig.session.StartExport(settings));
		rig.Tick(3);
		EXPECT_TRUE(rig.session.IsExporting());
		rig.session.CancelExport();
		EXPECT_FALSE(rig.session.TakeExportResult().has_value());
		const Session::ExportResult result = rig.FinishExport();
		EXPECT_FALSE(rig.session.IsExporting());
		EXPECT_FALSE(result.status);
		EXPECT_TRUE(result.status.message.empty());
		EXPECT_FALSE(std::filesystem::exists(settings.path));
		EXPECT_FALSE(rig.session.TakeExportResult().has_value());
	}

	TEST(SessionTest, RenderedTrackIsBelowSource) {
		SessionRig rig;
		const TrackID loud = rig.AddTrack("Loud");
		const TrackID source = rig.AddTrack("Drums/Kick?");
		rig.AddTrack("Last");
		const std::filesystem::path tone = rig.MakeFile("Tone.wav");
		rig.AddFile(loud, 0.0, tone);
		rig.AddFile(source, 2.0, tone);
		rig.Apply([&](Draft& draft) {
			draft.EditTrack(source)->mixer.volumeDb = -6.0;
			draft.EditTrack(source)->color = Color{51, 102, 153};
			draft.EditTrack(loud)->mixer.solo = true;
		});
		const usize step = rig.GetStep();
		EXPECT_FALSE(rig.session.StartRender(source, 2.0, 2.0));
		ASSERT_TRUE(rig.session.StartRender(source, 2.0, 4.0));
		const Session::ExportResult result = rig.FinishExport();
		ASSERT_TRUE(result.status) << result.status.message;
		EXPECT_EQ(PathText(result.path), PathText(rig.folder / "Rendered" / "DrumsKick Render.wav"));
		EXPECT_EQ(rig.GetStep(), step + 1);
		EXPECT_EQ(Describe(rig.Get().tracks), "Loud Drums/Kick? DrumsKick Render Last");
		const Track& track = *find::TrackByID(rig.Get(), result.track);
		EXPECT_EQ(track.color, (Color{51, 102, 153}));
		ASSERT_EQ(track.clips.size(), 1u);
		EXPECT_EQ(track.clips[0]->start, 2.0);
		EXPECT_GE(track.clips[0]->GetAudio()->length, 1.0);
		EXPECT_LT(track.clips[0]->GetAudio()->length, 2.0);
		Sample sample;
		ASSERT_TRUE(LoadSample(result.path, sample));
		EXPECT_NEAR(GetPeak(sample.left), 0.25, 0.01);

		ASSERT_TRUE(rig.session.StartRender(source, 2.0, 4.0));
		EXPECT_EQ(rig.FinishExport().path.filename(), "DrumsKick Render 2.wav");
	}

	TEST(SessionTest, RenderWaitsWhileDragging) {
		SessionRig rig;
		const TrackID track = rig.AddTrack("Lead");
		rig.AddFile(track, 0.0, rig.MakeFile("Tone.wav"));
		ASSERT_TRUE(rig.session.StartRender(track, 0.0, 1.0));
		const i32 owner = 0;
		const auto drag = [&](f64 way) {
			rig.GetDocument().Drag(&owner, "Pan", [&](Draft& draft) { draft.EditTrack(track)->mixer.pan += way; });
		};
		drag(0.2);
		while (!rig.session.GetEngine().GetExport()->IsDone())
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		rig.Tick(3);
		EXPECT_FALSE(rig.session.GetLastExport());
		drag(0.3);
		rig.GetDocument().EndDrag();
		const Session::ExportResult result = rig.FinishExport();
		EXPECT_EQ(find::TrackByID(rig.Get(), track)->mixer.pan, 0.3);
		const AudioClip& audio = *find::TrackByID(rig.Get(), result.track)->clips.at(0)->GetAudio();
		EXPECT_TRUE(rig.session.IsReadingFiles());
		EXPECT_EQ(audio.length, result.seconds);
		rig.Settle();
		EXPECT_TRUE(rig.session.GetMissingFiles().empty());
		EXPECT_EQ(find::TrackByID(rig.Get(), result.track)->clips[0]->GetAudio()->fileLength, result.seconds);
	}

	TEST(SessionTest, RenderStaysInItsProject) {
		SessionRig rig;
		const TrackID track = rig.AddTrack("Lead");
		rig.AddFile(track, 0.0, rig.MakeFile("Tone.wav"));
		ASSERT_TRUE(rig.session.StartRender(track, 0.0, 1.0));
		while (!rig.session.GetEngine().GetExport()->IsDone())
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		rig.session.New();
		rig.Tick(3);
		EXPECT_TRUE(rig.Get().tracks.empty());
		EXPECT_FALSE(rig.session.IsModified());
	}

	TEST(SessionTest, RenderedGroupIsBelowChildren) {
		SessionRig rig;
		const TrackID kick = rig.AddTrack("Kick");
		const TrackID snare = rig.AddTrack("Snare");
		const std::filesystem::path tone = rig.MakeFile("Tone.wav");
		rig.AddFile(kick, 0.0, tone);
		rig.AddFile(snare, 0.0, tone);
		const TrackID group = rig.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {kick, snare}); });
		const std::string name = find::TrackByID(rig.Get(), group)->name;
		ASSERT_TRUE(rig.session.StartRender(group, 0.0, 1.0));
		const Session::ExportResult result = rig.FinishExport();
		ASSERT_TRUE(result.status);
		EXPECT_EQ(Describe(rig.Get().tracks), name + "(Kick Snare) " + name + " Render");
		EXPECT_NEAR(result.peak, 1.0, 0.01);
	}
}
