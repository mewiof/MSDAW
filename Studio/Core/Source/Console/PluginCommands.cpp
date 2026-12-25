#include "Base/File.h"
#include "Base/Text.h"
#include "Console/Commands.h"
#include "Host/PluginFile.h"
#include "Host/PluginScanner.h"
#include "Media/WaveWriter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <vector>

namespace daw::console {
	namespace {
		constexpr u32 kOldBlock = 2 * kBlockFrames;

		PluginRef MakeRef(const std::string& path, const std::string& classID) {
			PluginRef ref;
			ref.format = Lower(PathText(TextPath(path).extension())) == ".vst3" ? PluginFormat::VST3 : PluginFormat::VST2;
			ref.path = path;
			ref.classID = classID == "-" ? std::string() : classID;
			return ref;
		}

		// leaked, some plugins crash on close
		std::shared_ptr<PluginInstance> Open(const std::string& path, const std::string& classID, const PluginState* state = nullptr) {
			static auto* sOpened = new std::vector<std::shared_ptr<PluginInstance>>();
			Status status;
			std::shared_ptr<PluginInstance> plugin = OpenPlugin(MakeRef(path, classID), state, kSampleRate, false, status);
			if (!status)
				std::fprintf(stderr, "%s\n", status.message.c_str());
			if (!plugin) {
				std::printf("could not open %s\n", path.c_str());
				return nullptr;
			}
			sOpened->push_back(plugin);
			return plugin;
		}

		bool ReadState(const std::string& path, PluginState& state) {
			std::string bytes;
			if (const Status status = ReadFile(TextPath(path), bytes); !status) {
				std::printf("could not load state %s\n", path.c_str());
				return false;
			}
			state.data.assign(bytes.begin(), bytes.end());
			return true;
		}

		bool WriteBytes(const std::string& path, const std::vector<u8>& bytes) {
			const Status status = WriteFileAtomic(TextPath(path), {(const char*)bytes.data(), bytes.size()});
			if (!status)
				std::fprintf(stderr, "%s\n", status.message.c_str());
			return status.ok;
		}

		class Runner {
		public:
			Runner(PluginInstance& plugin, bool playing) : mPlugin(plugin) {
				mPlay.sampleRate = kSampleRate;
				mPlay.bpm = 140.0;
				mPlay.playing = playing;
				mPlay.jumped = playing;
			}

			void Run(std::span<const MIDIEvent> notes = {}, std::span<const ParamEvent> params = {}) {
				std::fill_n(left, kBlockFrames, 0.0f);
				std::fill_n(right, kBlockFrames, 0.0f);
				ProcessContext context;
				context.left = left;
				context.right = right;
				context.frames = kBlockFrames;
				context.notes = notes;
				context.params = params;
				context.play = mPlay;
				mPlugin.Process(context);
				mPlay.clock += kBlockFrames;
				mPlay.jumped = false;
				if (mPlay.playing) {
					mPlay.frame += kBlockFrames;
					mPlay.beat += kBlockFrames * mPlay.GetBeatsPerFrame();
				}
			}

			f32 left[kBlockFrames] = {};
			f32 right[kBlockFrames] = {};
		private:
			PluginInstance& mPlugin;
			PlayState mPlay;
		};
	}

	int ListParams(Arguments arguments) {
		PluginState state;
		if (arguments.size() > 2 && !ReadState(arguments[2], state))
			return 1;
		const std::shared_ptr<PluginInstance> plugin = Open(arguments[0], arguments.size() > 1 ? arguments[1] : "-", arguments.size() > 2 ? &state : nullptr);
		if (!plugin)
			return 1;
		std::printf("# %s instrument=%d params=%u\n", plugin->GetRef().name.c_str(), plugin->GetRef().instrument ? 1 : 0, plugin->GetParamCount());
		for (u32 i = 0; i < plugin->GetParamCount(); ++i) {
			const f64 value = plugin->GetValue(i);
			std::printf("%u\t%s\t%.6f\t%s\n", i, plugin->GetParams()[i].legacyName.c_str(), value, plugin->Probe(i, value).c_str());
		}
		return 0;
	}

	int Sweep(Arguments arguments) {
		const std::optional<u32> index = ReadNumber<u32>(arguments[2]);
		const std::optional<u32> steps = ReadNumber<u32>(arguments[3]);
		if (!index || !steps)
			return kWrongUsage;
		const std::shared_ptr<PluginInstance> plugin = Open(arguments[0], arguments[1]);
		if (!plugin)
			return 1;
		if (*index >= plugin->GetParamCount()) {
			std::printf("it has %u parameters\n", plugin->GetParamCount());
			return 1;
		}
		const u32 last = std::max(*steps, 1u);
		for (u32 i = 0; i <= last; ++i) {
			const f64 value = (f64)i / last;
			std::printf("%.6f\t%s\n", value, plugin->Probe(*index, value).c_str());
		}
		return 0;
	}

	int WriteState(Arguments arguments) {
		const std::shared_ptr<PluginInstance> plugin = Open(arguments[0], arguments[1]);
		if (!plugin)
			return 1;
		const PluginState state = plugin->SaveState();
		if (!WriteBytes(arguments[2], state.data))
			return 1;
		std::printf("wrote %zu bytes\n", state.data.size());
		return 0;
	}

	int ListClasses(Arguments arguments) {
		std::vector<PluginInfo> plugins;
		if (const Status status = DescribePlugin(TextPath(arguments[0]), plugins); !status) {
			std::printf("could not open %s\n", arguments[0].c_str());
			std::fprintf(stderr, "%s\n", status.message.c_str());
			return 1;
		}
		for (const PluginInfo& info : plugins)
			std::printf("%s\t%s\tsynth=%d\n", info.ref.classID.empty() ? "-" : info.ref.classID.c_str(), info.ref.name.c_str(), info.ref.instrument ? 1 : 0);
		return 0;
	}

	int Probe(Arguments arguments) {
		const std::optional<u32> stateFirst = ReadNumber<u32>(arguments[4]);
		const std::optional<u32> pitch = ReadNumber<u32>(arguments[5]);
		if (!stateFirst || !pitch || *pitch > 127)
			return kWrongUsage;
		PluginState state;
		const bool hasState = arguments[2] != "-";
		if (hasState && !ReadState(arguments[2], state))
			return 1;
		const std::shared_ptr<PluginInstance> plugin = Open(arguments[0], arguments[1], hasState && *stateFirst ? &state : nullptr);
		if (!plugin)
			return 1;
		if (hasState && !*stateFirst)
			(void)plugin->LoadState(state);

		WaveWriter writer;
		if (const Status status = writer.Open(TextPath(arguments[3]), (u32)kSampleRate, WaveFormat::PCM16, false); !status) {
			std::printf("could not write %s\n", arguments[3].c_str());
			return 1;
		}
		constexpr u32 kBlocks = (u32)(2.0 * kSampleRate) / kOldBlock;
		const MIDIEvent on = MIDIEvent::NoteOn(0, (u8)*pitch, 100, 0);
		const MIDIEvent off = MIDIEvent::NoteOff(0, (u8)*pitch, 0);
		Runner runner(*plugin, true);
		f64 sum = 0.0;
		for (u32 i = 0; i < kBlocks * 2; ++i) {
			std::span<const MIDIEvent> notes;
			if (i == 4 * 2)
				notes = {&on, 1};
			else if (i == kBlocks / 2 * 2)
				notes = {&off, 1};
			runner.Run(notes);
			for (u32 frame = 0; frame < kBlockFrames; ++frame)
				sum += (f64)runner.left[frame] * runner.left[frame] + (f64)runner.right[frame] * runner.right[frame];
			(void)writer.Write(runner.left, runner.right, kBlockFrames);
		}
		std::printf("rms %.5f\n", std::sqrt(sum / (kBlocks * kOldBlock * 2.0)));
		return writer.Close() ? 0 : 1;
	}

	int Bake(Arguments arguments) {
		PluginState state;
		const bool hasState = arguments[2] != "-";
		if (hasState && !ReadState(arguments[2], state))
			return 1;
		const std::shared_ptr<PluginInstance> plugin = Open(arguments[0], arguments[1], hasState ? &state : nullptr);
		if (!plugin)
			return 1;
		std::string text;
		if (const Status status = ReadFile(TextPath(arguments[3]), text); !status) {
			std::printf("%s\n", status.message.c_str());
			return 1;
		}
		std::istringstream lines(text);
		i64 index = 0;
		f64 value = 0.0;
		std::vector<ParamEvent> params;
		while (lines >> index >> value) {
			if (index >= 0 && index < (i64)plugin->GetParamCount())
				params.push_back({0, plugin->GetParams()[(usize)index].key, std::clamp(value, 0.0, 1.0)});
		}
		for (const ParamEvent& param : params)
			plugin->Show(plugin->FindParam(param.key), param.value);
		Runner runner(*plugin, false);
		runner.Run({}, params);
		for (u32 i = 1; i < 4 * 2; ++i)
			runner.Run();
		const PluginState changed = plugin->SaveState();
		if (!WriteBytes(arguments[4], changed.data))
			return 1;
		std::printf("set %zu parameters, wrote %zu bytes\n", params.size(), changed.data.size());
		return 0;
	}

	int ScanWorker(Arguments arguments) {
		return RunScanWorker(TextPath(arguments[0]), TextPath(arguments[1])) ? 0 : 1;
	}
}
