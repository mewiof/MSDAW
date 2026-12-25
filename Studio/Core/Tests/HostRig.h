#pragma once

#include "Base/Text.h"
#include "Desk.h"
#include "Host/PluginFile.h"
#include "Host/PluginInstance.h"
#include "Host/PluginLibrary.h"
#include "Plugins/TestPlugin.h"
#include "Rig.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace daw::test {
	inline const std::filesystem::path kPlugins = MSDAW_TEST_PLUGINS;
	inline constexpr const char* kSynthID = "11111111222222223333333344444442";

	inline std::string VST2(const std::string& name) { return name + std::string(GetPluginExtension()); }

	inline PluginRef MakeRef(const std::string& file, const std::string& classID = {}) {
		PluginRef ref;
		ref.format = file.ends_with(".vst3") ? PluginFormat::VST3 : PluginFormat::VST2;
		ref.path = PathText(kPlugins / file);
		ref.classID = classID;
		return ref;
	}

	struct PluginExports {
		TestPluginLog* log = nullptr;
		TestPluginDo act = nullptr;

		explicit PluginExports(const PluginRef& ref) {
			Status status;
			void* library = OpenLibrary(ResolvePluginPath(TextPath(ref.path)), status);
			log = ((TestPluginGetLog)FindFunction(library, "TestGetLog"))();
			act = (TestPluginDo)FindFunction(library, "TestDo");
		}
	};

	class HostRig {
	public:
		explicit HostRig(const std::string& file, const std::string& classID = {}, const PluginState* state = nullptr) {
			const PluginRef ref = MakeRef(file, classID);
			plugin = OpenPlugin(ref, state, 48000.0, false, status);
			const PluginExports exports(ref);
			log = exports.log;
			mDo = exports.act;
			play.sampleRate = 48000.0;
		}
		~HostRig() {
			plugin.reset();
			EXPECT_EQ(log->instances, 0);
			EXPECT_EQ(log->mistakes, 0);
			EXPECT_EQ(log->strays, 0);
		}

		void Do(TestPluginAct act, i32 index = 0, f64 value = 0.0) { mDo(act, index, value); }

		Stereo Run(u32 blocks, const std::vector<MIDIEvent>& notes = {}, const std::vector<ParamEvent>& params = {}) {
			Stereo out((usize)blocks * kBlockFrames);
			std::fill(out.left.begin(), out.left.end(), input[0]);
			std::fill(out.right.begin(), out.right.end(), input[1]);
			const std::vector<f32> detector(kBlockFrames, side);
			for (u32 block = 0; block < blocks; ++block) {
				const u32 begin = block * kBlockFrames;
				std::vector<MIDIEvent> blockNotes;
				std::vector<ParamEvent> blockParams;
				for (MIDIEvent event : notes) {
					if (event.frame >= begin && event.frame < begin + kBlockFrames) {
						event.frame -= begin;
						blockNotes.push_back(event);
					}
				}
				for (ParamEvent event : params) {
					if (event.frame >= begin && event.frame < begin + kBlockFrames) {
						event.frame -= begin;
						blockParams.push_back(event);
					}
				}
				const auto made = std::make_unique<MIDIList>();
				ProcessContext context;
				context.left = out.left.data() + begin;
				context.right = out.right.data() + begin;
				context.frames = kBlockFrames;
				context.notes = blockNotes;
				context.params = blockParams;
				context.made = made.get();
				context.detector = side != 0.0f ? detector.data() : nullptr;
				context.play = play;
				plugin->Process(context);
				forgotten += context.forgot;
				for (MIDIEvent event : made->Get()) {
					event.frame += begin;
					this->made.push_back(event);
				}
				play.clock += kBlockFrames;
				play.jumped = false;
				if (play.playing) {
					play.frame += kBlockFrames;
					play.beat += kBlockFrames * play.GetBeatsPerFrame();
				}
			}
			return out;
		}

		std::string DescribeEvents(i32 from = 0) const {
			std::string text;
			for (i32 i = from; i < log->eventCount; ++i) {
				const TestPluginLog::Event& event = log->events[i];
				text += std::format("{}{:x} {} {} @{}", text.empty() ? "" : ", ", event.status, event.data1, event.data2, event.at);
			}
			return text;
		}
		std::string DescribeValues(i32 from = 0) const {
			std::string text;
			for (i32 i = from; i < log->valueCount; ++i)
				text += std::format("{}{}={:.2f} @{}", text.empty() ? "" : ", ", log->values[i].id, log->values[i].value, log->values[i].at);
			return text;
		}
		std::string DescribePluginEvents() {
			constexpr const char* kNames[] = {"loaded", "begin", "edit", "end", "values", "params", "latency", "touched", "editor"};
			std::string text;
			for (const PluginEvent& event : plugin->TakeEvents()) {
				text += std::format("{}{}", text.empty() ? "" : ", ", kNames[(usize)event.kind]);
				if (event.kind >= PluginEvent::Kind::Begin && event.kind <= PluginEvent::Kind::End)
					text += std::format(" {}", plugin->FindParam(event.key));
				if (event.kind == PluginEvent::Kind::Edit)
					text += std::format("={:.2f}", event.value);
			}
			return text;
		}

		std::shared_ptr<PluginInstance> plugin;
		Status status;
		TestPluginLog* log = nullptr;
		PlayState play;
		std::array<f32, 2> input = {0.5f, 0.25f};
		f32 side = 0.0f;
		u32 forgotten = 0;
		std::vector<MIDIEvent> made;
	private:
		TestPluginDo mDo = nullptr;
	};
}
