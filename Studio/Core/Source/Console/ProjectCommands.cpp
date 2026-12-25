#include "Base/File.h"
#include "Base/Text.h"
#include "Console/Commands.h"
#include "Edit/ClipEdits.h"
#include "Edit/CurveEdits.h"
#include "Edit/DeviceEdits.h"
#include "Format/LegacyNames.h"
#include "Session/Session.h"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace daw::console {
	namespace {
		struct Range {
			f64 start = 0.0;
			f64 end = 0.0;

			bool IsWhole() const { return start == 0.0 && end == 0.0; }
		};

		std::optional<Range> ReadRange(Arguments fields) {
			if (fields.empty())
				return Range();
			const std::optional<f64> start = ReadNumber<f64>(fields[0]);
			const std::optional<f64> end = fields.size() > 1 ? ReadNumber<f64>(fields[1]) : std::nullopt;
			if (!start || !end || *start < 0.0)
				return std::nullopt;
			const Range range = {*start, *end};
			return range.IsWhole() || *end > *start ? std::optional(range) : std::nullopt;
		}

		class Workshop {
		public:
			explicit Workshop(std::optional<u32> helpers) : mSession({GetAppFolder(), {}, helpers, true}) {}

			bool Open(const std::string& path) {
				std::vector<std::string> warnings;
				if (const Status status = mSession.Open(TextPath(path), warnings); !status) {
					std::fprintf(stderr, "%s\n", status.message.c_str());
					return false;
				}
				for (const std::string& warning : warnings)
					std::fprintf(stderr, "%s\n", warning.c_str());
				mSession.LoadEverything();
				ForEachDevice([&](const Device& device) {
					if (device.GetPlugin() && !mSession.GetPlugins().Find(device.id))
						std::fprintf(stderr, "missing: %s (%s): %s\n", device.GetPlugin()->ref.name.c_str(), device.GetPlugin()->ref.path.c_str(), mSession.GetPlugins().GetError(device.id).c_str());
				});
				for (const std::string& file : mSession.GetMissingFiles())
					std::fprintf(stderr, "missing: %s\n", file.c_str());
				return true;
			}

			Status Render(const std::string& path, const Range& range) {
				Exporter::Settings settings;
				settings.path = TextPath(path);
				settings.format = WaveFormat::PCM16;
				settings.dither = false;
				settings.start = range.start;
				settings.end = range.IsWhole() ? edits::GetContentEnd(Get()) + Session::kExportTailBeats : range.end;
				settings.sampleRate = kSampleRate;
				if (const Status status = mSession.StartExport(std::move(settings)); !status)
					return status;
				for (;;) {
					EditorWindow::Pump();
					mSession.Update(std::chrono::duration<f64>(std::chrono::steady_clock::now().time_since_epoch()).count());
					if (const std::optional<Session::ExportResult> result = mSession.TakeExportResult())
						return result->status;
					mSession.GetEngine().GetExport()->Wait(std::chrono::milliseconds(5));
				}
			}

			Session& GetSession() { return mSession; }
			const Project& Get() { return mSession.GetDocument().Get(); }
			u32 CountTracks() {
				u32 count = 0;
				find::ForEachTrack(Get().tracks, [&](const Track&, u32) { ++count; });
				return count;
			}
			const Track* FindTrack(i32 index) {
				if (index < 0)
					return Get().master.get();
				const Track* found = nullptr;
				i32 at = 0;
				find::ForEachTrack(Get().tracks, [&](const Track& track, u32) {
					if (at++ == index)
						found = &track;
				});
				return found;
			}
		private:
			void ForEachDevice(const std::function<void(const Device&)>& visit) {
				find::ForEachTrack(Get().tracks, [&](const Track& track, u32) { find::ForEachDevice(track.devices, visit); });
				find::ForEachDevice(Get().master->devices, visit);
			}

			Session mSession;
		};

		// leaked, some plugins crash on close
		Workshop& MakeWorkshop(std::optional<u32> helpers) {
			static Workshop* sWorkshop = nullptr;
			sWorkshop = new Workshop(helpers);
			return *sWorkshop;
		}
	}

	int Render(Arguments arguments) {
		const std::optional<Range> range = ReadRange(arguments.subspan(2));
		if (!range)
			return kWrongUsage;
		Workshop& workshop = MakeWorkshop({});
		if (!workshop.Open(arguments[0])) {
			std::printf("could not open %s\n", arguments[0].c_str());
			return 1;
		}
		std::printf("loaded %u tracks\n", workshop.CountTracks());
		const Status status = workshop.Render(arguments[1], *range);
		if (!status) {
			std::printf("render failed: %s\n", status.message.c_str());
			return 1;
		}
		std::printf("rendered %s\n", arguments[1].c_str());
		return 0;
	}

	namespace {
		class Server {
		public:
			explicit Server(Workshop& workshop) : mWorkshop(workshop) {}

			void Run() {
				struct Command {
					usize needed;
					bool (Server::*run)(Arguments fields);
				};
				static const std::map<std::string_view, Command> kCommands = {
					{"load", {1, &Server::Load}},
					{"set", {4, &Server::Set}},
					{"chunk", {3, &Server::LoadState}},
					{"save", {3, &Server::SaveState}},
					{"text", {3, &Server::Tell}},
					{"mute", {2, &Server::Mute}},
					{"curve", {4, &Server::SetCurve}},
					{"render", {3, &Server::Render}}};
				std::string line;
				while (std::getline(std::cin, line)) {
					if (line.ends_with('\r'))
						line.pop_back();
					if (line.empty())
						continue;
					std::vector<std::string> fields;
					for (usize at = 0; at <= line.size();) {
						const usize end = std::min(line.find('\t', at), line.size());
						fields.push_back(line.substr(at, end - at));
						at = end + 1;
					}
					if (fields[0] == "quit")
						return;
					const auto command = kCommands.find(fields[0]);
					const Arguments rest = Arguments(fields).subspan(1);
					const bool known = command != kCommands.end() && rest.size() >= command->second.needed && (mLoaded || fields[0] == "load");
					std::printf("%s\n", known && (this->*command->second.run)(rest) ? "ok" : "err");
					std::fflush(stdout);
				}
			}
		private:
			Document& GetDocument() { return mWorkshop.GetSession().GetDocument(); }
			PluginInstance* FindPlugin(const Device& device) { return mWorkshop.GetSession().GetPlugins().Find(device.id); }

			const Track* FindTrack(const std::string& text) {
				const std::optional<i32> index = ReadNumber<i32>(text);
				return index ? mWorkshop.FindTrack(*index) : nullptr;
			}

			static usize ReadIndex(const std::string& text) {
				const std::optional<u32> index = ReadNumber<u32>(text);
				return index ? *index : (usize)-1;
			}

			const Device* FindDevice(const std::string& track, const std::string& path) {
				const Track* host = FindTrack(track);
				if (!host)
					return nullptr;
				const std::vector<Ref<Device>>* devices = &host->devices;
				for (usize at = 0;;) {
					const auto next = [&] {
						const usize end = std::min(path.find('.', at), path.size());
						const usize index = ReadIndex(path.substr(at, end - at));
						at = end + 1;
						return index;
					};
					const usize index = next();
					if (index >= devices->size())
						return nullptr;
					const Device& device = *(*devices)[index];
					if (at > path.size())
						return &device;
					const usize chain = next();
					if (at > path.size() || !device.GetRack() || chain >= device.GetRack()->chains.size())
						return nullptr;
					devices = &device.GetRack()->chains[chain]->devices;
				}
			}

			std::optional<ParamRef> FindParam(const Device& device, const std::string& text) {
				const usize index = ReadIndex(text);
				if (const PluginInstance* plugin = FindPlugin(device))
					return index < plugin->GetParamCount() ? std::optional(ParamRef{device.id, plugin->GetParams()[index].key, plugin->GetParams()[index].name}) : std::nullopt;
				return index < device.values.size() ? std::optional(ParamRef{device.id, (ParamKey)index, {}}) : std::nullopt;
			}

			bool Load(Arguments fields) { return mLoaded = mWorkshop.Open(fields[0]); }

			bool Set(Arguments fields) {
				const Device* device = FindDevice(fields[0], fields[1]);
				const std::optional<ParamRef> param = device ? FindParam(*device, fields[2]) : std::nullopt;
				const std::optional<f64> value = ReadNumber<f64>(fields[3]);
				if (!param || !value)
					return false;
				GetDocument().Amend([&](Draft& draft) { edits::SetParam(draft, *param, *value); });
				return true;
			}

			bool LoadState(Arguments fields) {
				const Device* device = FindDevice(fields[0], fields[1]);
				std::string bytes;
				if (!device || !device->GetPlugin() || !ReadFile(TextPath(fields[2]), bytes) || bytes.empty())
					return false;
				auto state = std::make_shared<PluginState>();
				state->data.assign(bytes.begin(), bytes.end());
				GetDocument().Amend([&, id = device->id](Draft& draft) {
					Plugin& plugin = *draft.EditDevice(id)->GetPlugin();
					plugin.state = std::make_shared<PluginStateCell>(PluginStateCell{state});
					plugin.values.clear();
				});
				mWorkshop.GetSession().LoadEverything();
				return true;
			}

			bool SaveState(Arguments fields) {
				const Device* device = FindDevice(fields[0], fields[1]);
				PluginInstance* plugin = device ? FindPlugin(*device) : nullptr;
				if (!plugin)
					return false;
				const PluginState state = plugin->SaveState();
				return !state.data.empty() && WriteFileAtomic(TextPath(fields[2]), {(const char*)state.data.data(), state.data.size()});
			}

			bool Tell(Arguments fields) {
				const Device* device = FindDevice(fields[0], fields[1]);
				const std::optional<ParamRef> param = device ? FindParam(*device, fields[2]) : std::nullopt;
				if (!param)
					return false;
				const f64 value = mWorkshop.GetSession().GetControls().GetValue(*param);
				PluginInstance* plugin = FindPlugin(*device);
				std::printf("=%s\n", plugin ? plugin->Probe(plugin->FindParam(param->key), value).c_str() : mWorkshop.GetSession().GetControls().Format(*param, value).c_str());
				return true;
			}

			bool Mute(Arguments fields) {
				const Track* track = FindTrack(fields[0]);
				const std::optional<i32> on = ReadNumber<i32>(fields[1]);
				if (!track || !on)
					return false;
				GetDocument().Amend([&, id = track->id](Draft& draft) { draft.EditTrack(id)->mixer.mute = *on != 0; });
				return true;
			}

			bool SetCurve(Arguments fields) {
				const Track* track = FindTrack(fields[0]);
				std::vector<f64> numbers;
				for (const std::string& field : fields.subspan(2)) {
					if (const std::optional<f64> number = ReadNumber<f64>(field))
						numbers.push_back(*number);
				}
				if (!track || numbers.size() != fields.size() - 2 || numbers.size() % 2 != 0)
					return false;
				std::map<DeviceID, std::vector<PluginParamName>> names;
				const std::optional<ParamRef> param = FindParamByName(*track, fields[1], [&](DeviceID id) -> const std::vector<PluginParamName>* {
					const PluginInstance* plugin = mWorkshop.GetSession().GetPlugins().Find(id);
					if (!plugin)
						return nullptr;
					std::vector<PluginParamName>& known = names[id];
					for (const PluginParam& entry : plugin->GetParams())
						known.push_back({entry.key, entry.legacyName});
					return &known;
				});
				if (!param)
					return false;
				GetDocument().Amend([&](Draft& draft) {
					edits::ClearCurve(draft, *param);
					for (usize i = 0; i < numbers.size(); i += 2)
						edits::AddPoint(draft, *param, numbers[i], numbers[i + 1]);
				});
				return true;
			}

			bool Render(Arguments fields) {
				const std::optional<Range> range = ReadRange(fields.subspan(1));
				if (!range)
					return false;
				const Status status = mWorkshop.Render(fields[0], *range);
				if (!status)
					std::fprintf(stderr, "%s\n", status.message.c_str());
				return status.ok;
			}

			Workshop& mWorkshop;
			bool mLoaded = false;
		};
	}

	int Serve(Arguments) {
		Server(MakeWorkshop(0)).Run();
		return 0;
	}
}
