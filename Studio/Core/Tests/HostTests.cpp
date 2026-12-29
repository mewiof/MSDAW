#include "Base/File.h"
#include "Base/Process.h"
#include "Host/CloseGuard.h"
#include "Host/FileDrops.h"
#include "Host/HeldNotes.h"
#include "Host/VST2Types.h"
#include "Host/VST3Support.h"
#include "Host/ValueBoard.h"
#include "HostRig.h"
#include "Stage.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>

namespace daw::test {
	static_assert(sizeof(void*) == 8);
	static_assert(sizeof(vst2::Effect) == 192);
	static_assert(offsetof(vst2::Effect, magic) == 0);
	static_assert(offsetof(vst2::Effect, dispatcher) == 8);
	static_assert(offsetof(vst2::Effect, setParameter) == 24);
	static_assert(offsetof(vst2::Effect, getParameter) == 32);
	static_assert(offsetof(vst2::Effect, numParameters) == 44);
	static_assert(offsetof(vst2::Effect, numInputs) == 48);
	static_assert(offsetof(vst2::Effect, numOutputs) == 52);
	static_assert(offsetof(vst2::Effect, flags) == 56);
	static_assert(offsetof(vst2::Effect, reserved2) == 72);
	static_assert(offsetof(vst2::Effect, initialDelay) == 80);
	static_assert(offsetof(vst2::Effect, uniqueID) == 112);
	static_assert(offsetof(vst2::Effect, processReplacing) == 120);
	static_assert(sizeof(vst2::Rect) == 8);
	static_assert(offsetof(vst2::Rect, top) == 0);
	static_assert(offsetof(vst2::Rect, left) == 2);
	static_assert(offsetof(vst2::Rect, bottom) == 4);
	static_assert(offsetof(vst2::Rect, right) == 6);
	static_assert(sizeof(vst2::Event) == 32);
	static_assert(sizeof(vst2::MIDIEvent) == 32);
	static_assert(offsetof(vst2::MIDIEvent, byteSize) == 4);
	static_assert(offsetof(vst2::MIDIEvent, deltaFrames) == 8);
	static_assert(offsetof(vst2::MIDIEvent, flags) == 12);
	static_assert(offsetof(vst2::MIDIEvent, noteLength) == 16);
	static_assert(offsetof(vst2::MIDIEvent, noteOffset) == 20);
	static_assert(offsetof(vst2::MIDIEvent, message) == 24);
	static_assert(offsetof(vst2::MIDIEvent, detune) == 28);
	static_assert(offsetof(vst2::MIDIEvent, noteOffVelocity) == 29);
	static_assert(offsetof(vst2::Events, numEvents) == 0);
	static_assert(offsetof(vst2::Events, reserved) == 8);
	static_assert(offsetof(vst2::Events, events) == 16);
	static_assert(sizeof(vst2::TimeInfo) == 88);
	static_assert(offsetof(vst2::TimeInfo, sampleRate) == 8);
	static_assert(offsetof(vst2::TimeInfo, nanoseconds) == 16);
	static_assert(offsetof(vst2::TimeInfo, ppqPosition) == 24);
	static_assert(offsetof(vst2::TimeInfo, tempo) == 32);
	static_assert(offsetof(vst2::TimeInfo, barStartPosition) == 40);
	static_assert(offsetof(vst2::TimeInfo, cycleStartPosition) == 48);
	static_assert(offsetof(vst2::TimeInfo, cycleEndPosition) == 56);
	static_assert(offsetof(vst2::TimeInfo, timeSignatureNumerator) == 64);
	static_assert(offsetof(vst2::TimeInfo, timeSignatureDenominator) == 68);
	static_assert(offsetof(vst2::TimeInfo, smpteOffset) == 72);
	static_assert(offsetof(vst2::TimeInfo, smpteFrameRate) == 76);
	static_assert(offsetof(vst2::TimeInfo, samplesToNextClock) == 80);
	static_assert(offsetof(vst2::TimeInfo, flags) == 84);

	class HostBothTest : public testing::TestWithParam<std::string> {
	protected:
		bool IsVST3() const { return GetParam().ends_with(".vst3"); }
		ParamKey Key(u32 index) const { return IsVST3() ? 1000 + index : index; }
	};
	INSTANTIATE_TEST_SUITE_P(Formats, HostBothTest, testing::Values(VST2("TestVST2"), "TestVST3.vst3"), [](const auto& info) { return info.param.starts_with("TestVST2") ? "VST2" : "VST3"; });

	TEST_P(HostBothTest, ReportsInfo) {
		HostRig rig(GetParam());
		ASSERT_TRUE(rig.status) << rig.status.message;
		EXPECT_EQ(rig.plugin->GetRef().name, "Test Effect");
		EXPECT_TRUE(rig.plugin->HasEditor());
		EXPECT_TRUE(rig.plugin->HasSidechain());
		EXPECT_TRUE(rig.plugin->HasNoteOutput());
		ASSERT_GE(rig.plugin->GetParamCount(), 4u);
		const PluginParam& gain = rig.plugin->GetParams()[0];
		EXPECT_EQ(gain.key, Key(0));
		EXPECT_EQ(gain.name, "Gain");
		EXPECT_EQ(gain.legacyName, "Gain");
		EXPECT_EQ(gain.unit, "%");
		EXPECT_EQ(gain.initial, 1.0);
		EXPECT_EQ(rig.plugin->GetValue(1), 0.5);
		EXPECT_EQ(rig.plugin->GetText(0), "100.0 %");
		EXPECT_EQ(rig.plugin->FindParam(Key(1)), 1u);
		EXPECT_EQ(rig.plugin->FindParam(77777), rig.plugin->GetParamCount());
	}

	TEST_P(HostBothTest, UsesSampleRate) {
		HostRig rig(GetParam());
		const Stereo out = rig.Run(3);
		EXPECT_EQ(rig.log->sampleRate, 48000.0);
		EXPECT_EQ(rig.log->maximumBlock, 256);
		EXPECT_EQ(rig.log->offline, 0);
		EXPECT_EQ(rig.log->frames, 768);
		EXPECT_FLOAT_EQ(out.left[700], 0.5f);
		EXPECT_FLOAT_EQ(out.right[700], 0.25f);

		rig.plugin->SetUp(96000.0, true);
		rig.Run(1);
		EXPECT_EQ(rig.log->sampleRate, 96000.0);
		EXPECT_EQ(rig.log->offline, 1);
		EXPECT_EQ(rig.log->starts, 2);
		EXPECT_EQ(rig.log->stops, 1);
		rig.plugin->Prepare(44100.0);
		rig.Run(1);
		EXPECT_EQ(rig.log->sampleRate, 44100.0);
		EXPECT_EQ(rig.log->offline, 1);
	}

	TEST_P(HostBothTest, NotesAreFrameAccurate) {
		HostRig rig(GetParam());
		const Stereo out = rig.Run(3, {MIDIEvent::NoteOn(5, 60, 100, 7), MIDIEvent::NoteOn(300, 64, 80, 8), MIDIEvent::NoteOff(600, 60, 7)});
		EXPECT_EQ(rig.DescribeEvents(), "90 60 100 @5, 90 64 80 @300, 80 60 0 @600");
		if (IsVST3())
			EXPECT_NEAR(out.left[4] + 0.05f, out.left[5], 1e-6);
		EXPECT_NEAR(out.left[511], 0.5f + 0.1f, 1e-6);
		EXPECT_NEAR(out.left[767], 0.5f + 0.05f, 1e-6);
	}

	TEST_P(HostBothTest, PassesPluginNotes) {
		HostRig rig(GetParam());
		rig.Run(2, {MIDIEvent::NoteOn(20, 60, 100, 7), MIDIEvent::NoteOff(280, 60, 7)});
		ASSERT_EQ(rig.made.size(), 2u);
		EXPECT_TRUE(rig.made[0].IsNoteOn());
		EXPECT_EQ(rig.made[0].data1, 72);
		EXPECT_EQ(rig.made[0].data2, 100);
		EXPECT_EQ(rig.made[0].frame, 20u);
		EXPECT_TRUE(rig.made[1].IsNoteOff());
		EXPECT_EQ(rig.made[1].frame, 280u);
	}

	TEST_P(HostBothTest, ReceivesSidechain) {
		HostRig rig(GetParam());
		rig.plugin->UseSidechain(true);
		rig.side = 0.25f;
		rig.plugin->SetValue(Key(2), 1.0);
		EXPECT_FLOAT_EQ(rig.Run(2).left[400], 0.75f);
		rig.side = 0.0f;
		EXPECT_FLOAT_EQ(rig.Run(2).left[400], 0.5f);
	}

	TEST_P(HostBothTest, ReceivesSongPosition) {
		HostRig rig(GetParam());
		rig.play.playing = true;
		rig.play.bpm = 90.0;
		rig.play.signature = {3, 8};
		rig.play.beat = 4.0;
		rig.play.frame = 128000;
		rig.play.looping = true;
		rig.play.loopStart = 2.0;
		rig.play.loopEnd = 6.0;
		rig.Run(1);
		EXPECT_EQ(rig.log->playing, 1);
		EXPECT_EQ(rig.log->cycling, 1);
		EXPECT_EQ(rig.log->tempo, 90.0);
		EXPECT_EQ(rig.log->numerator, 3);
		EXPECT_EQ(rig.log->denominator, 8);
		EXPECT_EQ(rig.log->position, 128000.0);
		EXPECT_EQ(rig.log->beat, 4.0);
		EXPECT_EQ(rig.log->bar, 3.0);
		EXPECT_EQ(rig.log->cycleStart, 2.0);
		EXPECT_EQ(rig.log->cycleEnd, 6.0);

		rig.play.playing = false;
		rig.Run(2);
		EXPECT_EQ(rig.log->playing, 0);
		EXPECT_EQ(rig.log->position, 128256.0);
	}

	TEST_P(HostBothTest, SetsValuesBeforeAudio) {
		HostRig rig(GetParam());
		rig.plugin->SetValue(Key(0), 0.5);
		EXPECT_FLOAT_EQ(rig.Run(1).left[0], 0.25f);
		EXPECT_EQ(rig.plugin->GetValue(0), 0.5);
		rig.plugin->SetValue(5555, 0.1);
		EXPECT_FLOAT_EQ(rig.Run(1).left[0], 0.25f);
	}

	TEST_P(HostBothTest, ResetEndsNotes) {
		HostRig rig(GetParam());
		rig.Run(1, {MIDIEvent::NoteOn(0, 60, 100, 1), MIDIEvent::NoteOn(0, 60, 100, 2), MIDIEvent::NoteOn(0, 67, 100, 3)});
		const i32 before = rig.log->eventCount;
		rig.plugin->Reset();
		const Stereo out = rig.Run(1, {MIDIEvent::NoteOn(0, 72, 100, 4)});
		i32 ends = 0;
		for (i32 i = before; i < rig.log->eventCount; ++i)
			ends += rig.log->events[i].status == 0x80;
		EXPECT_EQ(ends, 3) << rig.DescribeEvents(before);
		EXPECT_EQ(rig.log->events[rig.log->eventCount - 1].status, 0x90);
		EXPECT_FALSE(rig.log->eventCount == before + 1);
		const i32 after = rig.log->eventCount;
		rig.Run(1);
		EXPECT_EQ(rig.log->eventCount, after);
	}

	TEST_P(HostBothTest, RestoresState) {
		PluginState state;
		{
			HostRig rig(GetParam());
			rig.plugin->SetValue(Key(0), 0.25);
			rig.plugin->SetValue(Key(1), 0.75);
			rig.Run(1);
			state = rig.plugin->SaveState();
		}
		EXPECT_FALSE(state.data.empty());
		{
			HostRig rig(GetParam(), {}, &state);
			EXPECT_TRUE(rig.status) << rig.status.message;
			EXPECT_EQ(rig.plugin->GetValue(0), 0.25);
			EXPECT_EQ(rig.plugin->GetValue(1), 0.75);
			EXPECT_FLOAT_EQ(rig.Run(1).left[10], 0.125f);
			EXPECT_EQ(rig.DescribePluginEvents(), "");

			rig.plugin->SetValue(Key(0), 1.0);
			rig.Run(1);
			EXPECT_TRUE(rig.plugin->LoadState(state));
			rig.plugin->Update();
			EXPECT_EQ(rig.DescribePluginEvents(), "");
			rig.forgotten = 0;
			EXPECT_FLOAT_EQ(rig.Run(1).left[10], 0.125f);
			EXPECT_EQ(rig.forgotten, 1u);
			rig.Run(1);
			EXPECT_EQ(rig.forgotten, 1u);
		}
	}

	TEST_P(HostBothTest, ReportsUserEdits) {
		HostRig rig(GetParam());
		rig.Do(TestPluginAct::Begin, 1);
		rig.Do(TestPluginAct::Edit, 1, 0.6);
		rig.Do(TestPluginAct::Edit, 1, 0.7);
		rig.Do(TestPluginAct::End, 1);
		EXPECT_EQ(rig.DescribePluginEvents(), "begin 1, edit 1=0.60, edit 1=0.70, end 1");
		EXPECT_NEAR(rig.plugin->GetValue(1), 0.7, 1e-6);
		EXPECT_EQ(rig.plugin->AppliesEdits(), !IsVST3());

		std::thread([&] {
			rig.Do(TestPluginAct::Edit, 1, 0.1);
			rig.Do(TestPluginAct::Edit, 1, 0.2);
		}).join();
		EXPECT_EQ(rig.DescribePluginEvents(), "");
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "edit 1=0.20");
	}

	TEST_P(HostBothTest, HostValuesArentEdits) {
		HostRig rig(GetParam());
		rig.plugin->SetValue(Key(1), 0.3);
		rig.Run(2, {}, {{10, Key(1), 0.4}, {300, Key(1), 0.6}});
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "");
	}

	TEST_P(HostBothTest, PresetIsOneEvent) {
		HostRig rig(GetParam());
		rig.Do(TestPluginAct::LoadPreset, 0, 0.5);
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "values");
		EXPECT_EQ(rig.plugin->GetValue(0), 0.5);
	}

	TEST_P(HostBothTest, ReportsLatencyChange) {
		HostRig rig(GetParam());
		const Device device;
		EXPECT_EQ(rig.plugin->GetLatency(device), 0u);
		rig.Do(TestPluginAct::SetLatency, 0, 480.0);
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "latency");
		EXPECT_EQ(rig.plugin->GetLatency(device), 480u);
		rig.Run(1);
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "");
	}

	TEST_P(HostBothTest, ParsesTypedValues) {
		HostRig rig(GetParam());
		const std::optional<f64> value = rig.plugin->Parse(1, "25");
		ASSERT_TRUE(value);
		EXPECT_NEAR(*value, 0.25, 1e-6);
		EXPECT_EQ(rig.plugin->GetValue(1), 0.5);
		EXPECT_FALSE(rig.plugin->Parse(1, "loud"));
		EXPECT_EQ(rig.plugin->Probe(0, 0.4), "40.0 %");
		EXPECT_EQ(rig.plugin->GetValue(0), 1.0);
		EXPECT_EQ(rig.DescribePluginEvents(), "");
	}

	TEST_P(HostBothTest, CleanCutsTail) {
		HostRig rig(GetParam());
		rig.Run(1, {MIDIEvent::NoteOn(0, 60, 100, 1)});
		const u32 blocks = rig.plugin->GetBlockCount();
		rig.plugin->Clean();
		EXPECT_EQ(rig.plugin->GetBlockCount(), blocks);
		EXPECT_FLOAT_EQ(rig.Run(1).left[0], 0.5f);
		EXPECT_EQ(rig.plugin->GetBlockCount(), blocks + 1);
	}

	TEST_P(HostBothTest, ReconfiguresDuringAudio) {
		HostRig rig(GetParam());
		std::atomic<bool> stop{false};
		std::atomic<u32> blocks{0};
		std::thread audio([&] {
			for (i32 note = 0; !stop.load(); ++note) {
				rig.Run(1, {MIDIEvent::NoteOn(0, 60, 100, note), MIDIEvent::NoteOff(100, 60, note)}, {{0, Key(0), 0.5}});
				++blocks;
				std::this_thread::yield();
			}
		});
		const PluginState state = rig.plugin->SaveState();
		for (u32 i = 0; i < 200; ++i) {
			rig.plugin->SetUp(i % 2 ? 48000.0 : 44100.0, false);
			rig.plugin->LoadState(state);
			rig.Do(TestPluginAct::SetLatency, 0, i);
			rig.plugin->Update();
			for (const u32 before = blocks.load(); blocks.load() == before;)
				std::this_thread::yield();
		}
		stop = true;
		audio.join();
		EXPECT_GT(rig.forgotten, 0u);
		rig.Run(1, {}, {{0, Key(0), 0.5}});
		EXPECT_FLOAT_EQ(rig.Run(1).left[0], 0.25f);
	}

	TEST_P(HostBothTest, ExportWaitsForMainThread) {
		HostRig rig(GetParam());
		rig.play.offline = true;
		std::atomic<bool> stop{false};
		std::atomic<u32> blocks{0};
		u32 silent = 0;
		std::thread audio([&] {
			for (; !stop.load(); ++blocks)
				silent += GetPeak(rig.Run(1).left) == 0.0;
		});
		const PluginState state = rig.plugin->SaveState();
		for (u32 i = 0; i < 500; ++i) {
			rig.plugin->LoadState(state);
			for (const u32 before = blocks.load(); blocks.load() == before;)
				std::this_thread::yield();
		}
		stop = true;
		audio.join();
		EXPECT_EQ(silent, 0u);
	}

	TEST_P(HostBothTest, RestartDoesntRepeat) {
		HostRig rig(GetParam());
		rig.Do(TestPluginAct::Nag);
		rig.Do(TestPluginAct::SetLatency, 0, 64.0);
		const i32 before = rig.log->starts;
		for (u32 i = 0; i < 10; ++i)
			rig.plugin->Update();
		EXPECT_EQ(rig.log->starts, before + 1);
	}

	TEST_P(HostBothTest, RestartsWaitForExports) {
		HostRig rig(GetParam());
		rig.plugin->SetUp(48000.0, true);
		rig.play.offline = true;
		rig.Run(1, {MIDIEvent::NoteOn(0, 60, 100, 1)});
		const i32 before = rig.log->starts;
		rig.plugin->Clean();
		rig.Do(TestPluginAct::SetLatency, 0, 64.0);
		rig.plugin->Update();
		EXPECT_FLOAT_EQ(rig.Run(1).left[0], 0.55f);
		EXPECT_EQ(rig.log->starts, before);
		rig.plugin->SetUp(48000.0, false);
		EXPECT_EQ(rig.log->starts, before + 1);
		EXPECT_EQ(rig.plugin->GetLatency({}), 64u);

		rig.plugin->SetUp(48000.0, true);
		rig.plugin->SetUp(48000.0, true);
		EXPECT_EQ(rig.log->starts, before + 2);
		rig.Do(TestPluginAct::SetLatency, 0, 128.0);
		rig.plugin->Update();
		rig.plugin->SetUp(48000.0, true);
		EXPECT_EQ(rig.log->starts, before + 3);
		EXPECT_EQ(rig.plugin->GetLatency({}), 128u);
	}

	TEST_P(HostBothTest, SilentBeforeSetup) {
		Status status;
		HostRig rig(GetParam());
		rig.input = {1.0f, 1.0f};
		EXPECT_EQ(GetPeak(rig.Run(1).left), 1.0);
		EXPECT_EQ(rig.log->blocks, 1);
	}

	TEST_P(HostBothTest, WindowOpensAndCloses) {
		RunHidden([&] {
			HostRig rig(GetParam());
			EditorOptions options;
			options.position = std::array<i32, 2>{120, 80};
			ASSERT_TRUE(rig.plugin->OpenEditor(options));
			ASSERT_TRUE(rig.plugin->IsEditorOpen());
			EXPECT_EQ(rig.log->editorsOpened, 1);
			const std::array<i32, 2> first = rig.plugin->GetWindow()->GetSize();
			EXPECT_EQ(first[0], 320);
			EXPECT_EQ(first[1], IsVST3() ? 160 : 200);
			EXPECT_EQ(rig.plugin->GetWindow()->GetPosition(), (std::array<i32, 2>{120, 80}));
			EXPECT_TRUE(rig.plugin->OpenEditor(options));
			EXPECT_EQ(rig.log->editorsOpened, 1);

			rig.Do(TestPluginAct::Resize, 500, 250.0);
			PumpMessages();
			rig.plugin->Update();
			EXPECT_EQ(rig.plugin->GetWindow()->GetSize(), (std::array<i32, 2>{500, 250}));

			AskToClose(rig.plugin->GetWindow()->GetHandle());
			PumpMessages();
			EXPECT_FALSE(rig.plugin->IsEditorOpen());
			EXPECT_EQ(rig.log->editorsClosed, 1);

			ASSERT_TRUE(rig.plugin->OpenEditor({}));
			PumpMessages();
		});
	}

	TEST_P(HostBothTest, WindowClosesWithApp) {
		RunHidden([&] {
			void* app = OpenAppWindow();
			ASSERT_NE(app, nullptr);
			HostRig rig(GetParam());
			std::vector<EditorKey> keys;
			EditorOptions options;
			options.owner = app;
			options.onKey = [&](const EditorKey& key) { keys.push_back(key); };
			ASSERT_TRUE(rig.plugin->OpenEditor(options));
			PressSpace(rig.plugin->GetWindow()->GetHandle());
			EXPECT_EQ(keys, (std::vector<EditorKey>{{0x20, true}, {0x20, false}}));
			CloseAppWindow(app);
			EXPECT_FALSE(rig.plugin->IsEditorOpen());
			EXPECT_EQ(rig.log->editorsClosed, 1);
		});
	}

	TEST_P(HostBothTest, LostFocusReleasesKeys) {
		RunHidden([&] {
			void* app = OpenAppWindow();
			HostRig rig(GetParam());
			std::vector<EditorKey> keys;
			EditorOptions options;
			options.owner = app;
			options.onKey = [&](const EditorKey& key) { keys.push_back(key); };
			ASSERT_TRUE(rig.plugin->OpenEditor(options));
			void* window = rig.plugin->GetWindow()->GetHandle();
			FocusWindow(window);
			HoldSpace(window);
			FocusWindow(app);
			PumpMessages();
			EXPECT_EQ(keys, (std::vector<EditorKey>{{0x20, true}, {0x20, false}}));
			FocusWindow(window);
			HoldSpace(window);
			rig.plugin->CloseEditor();
			EXPECT_EQ(keys, (std::vector<EditorKey>{{0x20, true}, {0x20, false}, {0x20, true}, {0x20, false}}));
			CloseAppWindow(app);
		});
	}

	TEST_P(HostBothTest, KnowsWindowFocus) {
		RunHidden([&] {
			void* app = OpenAppWindow();
			HostRig rig(GetParam());
			EditorOptions options;
			options.owner = app;
			ASSERT_TRUE(rig.plugin->OpenEditor(options));
			FocusWindow(app);
			PumpMessages();
			EXPECT_FALSE(EditorWindow::HasFocus());
			FocusWindow(rig.plugin->GetWindow()->GetHandle());
			PumpMessages();
			EXPECT_TRUE(EditorWindow::HasFocus());
			rig.plugin->CloseEditor();
			PumpMessages();
			EXPECT_FALSE(EditorWindow::HasFocus());
			CloseAppWindow(app);
		});
	}

	HIDDEN_TEST(CloseGuardTest, CloseRequestLeavesWindowOpen) {
		void* window = OpenAppWindow();
		CloseGuard guard;
		guard.Hold(GetDisplay(), window);
		PumpMessages();
		EXPECT_FALSE(guard.TakeRequest());
		AskToClose(window);
		PumpMessages();
		EXPECT_TRUE(guard.TakeRequest());
		EXPECT_FALSE(guard.TakeRequest());
		guard.Release();
		CloseAppWindow(window);
	}

	HIDDEN_TEST(FileDropsTest, WindowTakesFiles) {
		void* window = OpenAppWindow();
		EXPECT_FALSE(TakesFiles(window));
		AcceptFileDrops(GetDisplay(), window);
		EXPECT_TRUE(TakesFiles(window));
		CloseAppWindow(window);
	}

	TEST(VST2HostTest, SplitsBlocksAtValueChanges) {
		HostRig rig(VST2("TestVST2"));
		rig.Run(1);
		const i32 before = rig.log->valueCount;
		const Stereo out = rig.Run(1, {MIDIEvent::NoteOn(150, 60, 100, 1)}, {{0, 0, 1.0}, {32, 0, 0.8}, {64, 0, 0.6}, {128, 0, 0.4}, {160, 0, 0.2}});
		EXPECT_EQ(rig.DescribeValues(before), "0=1.00 @256, 0=0.80 @320, 0=0.60 @320, 0=0.40 @384, 0=0.20 @448");
		EXPECT_EQ(rig.log->shortestBlock, 64);
		EXPECT_EQ(rig.DescribeEvents(), "90 60 100 @406");
		EXPECT_FLOAT_EQ(out.left[63], 0.5f);
		EXPECT_FLOAT_EQ(out.left[64], 0.3f);
	}

	TEST(VST2HostTest, RunsWholeBlocksWithoutChanges) {
		HostRig rig(VST2("TestVST2"));
		rig.Run(4);
		EXPECT_EQ(rig.log->blocks, 4);
		EXPECT_EQ(rig.log->shortestBlock, 256);
	}

	TEST(VST2HostTest, ResetSendsAllForms) {
		HostRig rig(VST2("TestVST2"));
		rig.Run(1, {MIDIEvent::NoteOn(0, 60, 100, 1)});
		const i32 before = rig.log->eventCount;
		rig.plugin->Reset();
		rig.Run(1);
		EXPECT_EQ(rig.log->eventCount - before, 1 + 16 * 2);
		EXPECT_TRUE(rig.DescribeEvents(before).starts_with("80 60 0 @256, b0 123 0 @256, b0 120 0 @256, b1 123 0 @256")) << rig.DescribeEvents(before);
	}

	TEST(VST2HostTest, DetectsInstruments) {
		HostRig rig(VST2("Synth"));
		EXPECT_TRUE(rig.plugin->GetRef().instrument);
		EXPECT_EQ(rig.plugin->GetRef().name, "Test Synth");
		EXPECT_FALSE(HostRig(VST2("TestVST2")).plugin->GetRef().instrument);
	}

	TEST(VST2HostTest, ParametersReplaceMissingState) {
		PluginState state;
		{
			HostRig rig(VST2("Plain"));
			rig.plugin->SetValue(1, 0.125);
			state = rig.plugin->SaveState();
			EXPECT_EQ(state.data.size(), 4 * sizeof(f32));
		}
		HostRig rig(VST2("Plain"), {}, &state);
		EXPECT_EQ(rig.plugin->GetValue(1), 0.125);
		EXPECT_EQ(rig.DescribePluginEvents(), "");
	}

	TEST(VST2HostTest, ListsShellPlugins) {
		std::vector<PluginInfo> infos;
		ASSERT_TRUE(DescribePlugin(kPlugins / VST2("Shell"), infos));
		ASSERT_EQ(infos.size(), 2u);
		EXPECT_EQ(infos[0].ref.name, "Test First");
		EXPECT_EQ(infos[1].ref.name, "Test Second");
		EXPECT_EQ(infos[1].ref.classID, "74737432");
		EXPECT_EQ(infos[1].vendor, "MSDAW Tests");
		HostRig rig(VST2("Shell"), infos[1].ref.classID);
		EXPECT_EQ(rig.plugin->GetRef().name, "Test Second");
	}

	TEST(VST2HostTest, DescribesRoundedValues) {
		HostRig rig(VST2("TestVST2"));
		rig.Do(TestPluginAct::Round, 1, 4.0);
		rig.plugin->SetValue(1, 0.3);
		EXPECT_EQ(rig.plugin->Format(1, 0.3), "25.0");
		EXPECT_EQ(rig.plugin->Format(1, 0.25), "25.0");
		EXPECT_EQ(rig.plugin->Format(1, 0.4), std::nullopt);
		rig.Do(TestPluginAct::Drift, 1, 0.75);
		EXPECT_EQ(rig.plugin->Format(1, 0.3), std::nullopt);
	}

	TEST(VST2HostTest, ReadsRenamedParameters) {
		HostRig rig(VST2("TestVST2"));
		rig.Do(TestPluginAct::Rename);
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "values, params");
		EXPECT_EQ(rig.plugin->GetParams()[1].name, "New Tone");
		EXPECT_EQ(rig.plugin->GetParams()[1].initial, 0.5);
		rig.Do(TestPluginAct::LoadPreset, 0, 0.5);
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "values");
	}

	HIDDEN_TEST(VST2HostTest, WindowCanBeLargerThanScreen) {
		HostRig rig(VST2("TestVST2"));
		ASSERT_TRUE(rig.plugin->OpenEditor({}));
		rig.Do(TestPluginAct::Resize, 1500, 5000.0);
		PumpMessages();
		EXPECT_EQ(rig.plugin->GetWindow()->GetSize(), (std::array<i32, 2>{1500, 5000}));
	}

	TEST(VST3HostTest, ListsClasses) {
		std::vector<PluginInfo> infos;
		ASSERT_TRUE(DescribePlugin(kPlugins / "TestVST3.vst3", infos));
		ASSERT_EQ(infos.size(), 2u);
		EXPECT_EQ(infos[0].ref.name, "Test Effect");
		EXPECT_EQ(infos[0].category, "Fx|Dynamics");
		EXPECT_FALSE(infos[0].ref.instrument);
		EXPECT_EQ(infos[1].ref.name, "Test Synth");
		EXPECT_TRUE(infos[1].ref.instrument);
		EXPECT_EQ(infos[1].version, "1.2.3");
		EXPECT_EQ(infos[1].vendor, "MSDAW Tests");
		HostRig rig("TestVST3.vst3", infos[1].ref.classID);
		EXPECT_EQ(rig.plugin->GetRef().name, "Test Synth");
	}

	TEST(VST3HostTest, OpensBundleFolders) {
		std::vector<PluginInfo> infos;
		ASSERT_TRUE(DescribePlugin(kPlugins / "Bundle.vst3", infos));
		EXPECT_EQ(infos.size(), 2u);
		EXPECT_EQ(TextPath(infos[0].ref.path), kPlugins / "Bundle.vst3" / "Contents" / GetBundleFolder() / ("Bundle" + std::string(GetBundleExtension())));
		HostRig rig("Bundle.vst3");
		EXPECT_TRUE(rig.status) << rig.status.message;
	}

	TEST(VST3HostTest, ClassIDsArePortable) {
		Steinberg::TUID id = {};
		Steinberg::FUID(0x01020304, 0x05060708, 0x090A0B0C, 0x0D0E0F10).toTUID(id);
		EXPECT_EQ(vst3::ToText(id), "0403020106050807090A0B0C0D0E0F10");
	}

	TEST(VST3HostTest, ReadsParameterGroupsAndFlags) {
		HostRig rig("TestVST3.vst3");
		const std::vector<PluginParam>& params = rig.plugin->GetParams();
		ASSERT_EQ(params.size(), 5u);
		EXPECT_EQ(params[0].group, "");
		EXPECT_EQ(params[1].group, "Oscillator");
		EXPECT_EQ(params[2].steps, 4u);
		EXPECT_TRUE(params[2].automatable);
		EXPECT_FALSE(params[2].hidden);
		EXPECT_FALSE(params[4].automatable);
		EXPECT_TRUE(params[4].hidden);
		EXPECT_EQ(rig.plugin->Format(0, 0.25), "25.0 %");
	}

	TEST(VST3HostTest, ValuesAreFrameAccurate) {
		HostRig rig("TestVST3.vst3");
		const Stereo out = rig.Run(2, {}, {{0, 1000, 0.8}, {32, 1000, 0.6}, {40, 1001, 0.1}, {300, 1000, 0.4}});
		EXPECT_EQ(rig.DescribeValues(), "1000=0.80 @0, 1000=0.60 @32, 1001=0.10 @40, 1000=0.40 @300");
		EXPECT_EQ(rig.log->blocks, 2);
		EXPECT_FLOAT_EQ(out.left[31], 0.4f);
		EXPECT_FLOAT_EQ(out.left[32], 0.3f);
	}

	TEST(VST3HostTest, SavesValuesWithoutAudio) {
		PluginState state;
		{
			HostRig rig("TestVST3.vst3");
			rig.plugin->SetValue(1000, 0.25);
			state = rig.plugin->SaveState();
			EXPECT_EQ(rig.DescribeValues(), "1000=0.25 @0");
			EXPECT_EQ(rig.log->frames, 0);
		}
		HostRig rig("TestVST3.vst3", {}, &state);
		EXPECT_FLOAT_EQ(rig.Run(1).left[0], 0.125f);
	}

	TEST(VST3HostTest, OpensOneQueuePerParameter) {
		vst3::ParameterChanges changes;
		i32 first = -1;
		EXPECT_NE(changes.addParameterData(5, first), nullptr);
		EXPECT_EQ(first, 0);
		changes.Resize(300);
		for (const u32 block : {0u, 1u}) {
			changes.Clear();
			for (const bool again : {false, true}) {
				for (i32 i = 0; i < 300; ++i) {
					i32 index = -1;
					Steinberg::Vst::IParamValueQueue* queue = changes.addParameterData(block + (u32)i * 4096, index);
					EXPECT_EQ(index, i) << again;
					EXPECT_EQ(queue, changes.getParameterData(index));
					EXPECT_EQ(queue->getParameterId(), block + (u32)i * 4096);
				}
			}
			EXPECT_EQ(changes.getParameterCount(), 300);
			i32 index = -1;
			EXPECT_NE(changes.addParameterData(77, index), nullptr);
			EXPECT_EQ(changes.getParameterCount(), 300);
			EXPECT_EQ(changes.Open(77), nullptr);
		}
	}

	TEST(VST3HostTest, SidechainNeedsSource) {
		HostRig rig("TestVST3.vst3");
		EXPECT_EQ(rig.log->sideActive, 0);
		rig.plugin->UseSidechain(true);
		EXPECT_EQ(rig.log->sideActive, 1);
		rig.plugin->SetUp(44100.0, false);
		EXPECT_EQ(rig.log->sideActive, 1);
		rig.plugin->UseSidechain(false);
		EXPECT_EQ(rig.log->sideActive, 0);
	}

	TEST(VST3HostTest, OnlyInputCanBeSidechain) {
		HostRig rig("TestVST3.vst3");
		rig.Do(TestPluginAct::OnlySide);
		rig.plugin->Update();
		rig.plugin->UseSidechain(true);
		EXPECT_TRUE(rig.plugin->HasSidechain());
		rig.plugin->SetValue(1002, 1.0);
		rig.side = 0.125f;
		EXPECT_FLOAT_EQ(rig.Run(1).left[10], 0.125f);
	}

	TEST(VST3HostTest, NoteInputDoesntMakeInstrument) {
		EXPECT_TRUE(HostRig("TestVST3.vst3", kSynthID).plugin->GetRef().instrument);
		HostRig rig("TestVST3.vst3");
		EXPECT_FALSE(rig.plugin->GetRef().instrument);
		EXPECT_TRUE(rig.plugin->HasNoteInput());
	}

	TEST(VST3HostTest, NotesKeepIDs) {
		HostRig rig("TestVST3.vst3");
		rig.Run(1, {MIDIEvent::NoteOn(0, 60, 100, 41), MIDIEvent::NoteOn(10, 60, 100, 42), MIDIEvent::NoteOff(20, 60, 41)});
		ASSERT_EQ(rig.log->eventCount, 3);
		EXPECT_EQ(rig.log->events[0].note, 41);
		EXPECT_EQ(rig.log->events[1].note, 42);
		EXPECT_EQ(rig.log->events[2].note, 41);
	}

	TEST(VST3HostTest, MapsControllers) {
		HostRig rig("TestVST3.vst3");
		rig.Run(1, {{12, 0xB0, 1, 127, -1}, {13, 0xB0, 7, 100, -1}, {14, 0xB3, 1, 20, -1}});
		EXPECT_EQ(rig.DescribeValues(), "1003=1.00 @12");
		EXPECT_EQ(rig.log->eventCount, 0);
		EXPECT_EQ(rig.plugin->GetValue(3), 0.0);
		rig.plugin->Update();
		EXPECT_EQ(rig.plugin->GetValue(3), 1.0);
	}

	TEST(VST3HostTest, ReadsOutputParameters) {
		HostRig rig("TestVST3.vst3");
		rig.Run(1);
		rig.plugin->Update();
		EXPECT_FLOAT_EQ((f32)rig.plugin->GetValue(4), 0.5f);
		EXPECT_EQ(rig.DescribePluginEvents(), "");
	}

	TEST(VST3HostTest, ResetFollowsProtocol) {
		HostRig rig("TestVST3.vst3");
		rig.Run(1);
		EXPECT_EQ(rig.log->resets, 0);
		rig.plugin->Reset();
		rig.Run(1);
		EXPECT_EQ(rig.log->resets, 1);
		EXPECT_EQ(rig.log->stops, 0);
	}

	TEST(VST3HostTest, RestoresBothStates) {
		HostRig rig("TestVST3.vst3");
		const PluginState state = rig.plugin->SaveState();
		EXPECT_EQ(state.data.size(), 5 * sizeof(f64));
		EXPECT_EQ(state.controller.size(), sizeof(i32));
		PluginState broken = state;
		broken.data.resize(3);
		EXPECT_FALSE(rig.plugin->LoadState(broken));
	}

	TEST(VST3HostTest, ReadsChangedParameters) {
		HostRig rig("TestVST3.vst3");
		const u32 revision = rig.plugin->GetParamRevision();
		rig.Do(TestPluginAct::Rename);
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "params");
		EXPECT_EQ(rig.plugin->GetParams()[1].name, "New Tone");
		EXPECT_EQ(rig.plugin->GetParamRevision(), revision);

		rig.Do(TestPluginAct::Shuffle);
		rig.plugin->Update();
		EXPECT_EQ(rig.plugin->GetParams()[0].name, "New Level");
		EXPECT_EQ(rig.plugin->GetParamCount(), 4u);
		EXPECT_EQ(rig.plugin->FindParam(1000), 4u);
		EXPECT_EQ(rig.plugin->FindParam(1001), 3u);
		EXPECT_NE(rig.plugin->GetParamRevision(), revision);

		rig.Do(TestPluginAct::Touch);
		rig.plugin->Update();
		EXPECT_EQ(rig.DescribePluginEvents(), "params, touched");
	}

	TEST(VST3HostTest, NewNamesDontTouchAudio) {
		HostRig rig("TestVST3.vst3");
		rig.Run(1);
		rig.forgotten = 0;
		rig.plugin->SetValue(1000, 0.5);
		rig.Do(TestPluginAct::Rename);
		rig.plugin->Update();
		EXPECT_FLOAT_EQ(rig.Run(1).left[0], 0.25f);
		EXPECT_EQ(rig.forgotten, 0u);
	}

	TEST(VST3HostTest, ValuesFollowTheirParameter) {
		HostRig rig("TestVST3.vst3");
		rig.Run(1);
		rig.plugin->SetValue(1003, 0.75);
		rig.Do(TestPluginAct::Edit, 1, 0.25);
		rig.Do(TestPluginAct::Shuffle);
		rig.plugin->Update();
		rig.Run(1);
		EXPECT_EQ(rig.DescribeValues(), "1003=0.75 @256");
		const std::vector<PluginEvent> events = rig.plugin->TakeEvents();
		ASSERT_FALSE(events.empty());
		EXPECT_EQ(events[0].key, 1001u);
		EXPECT_EQ(events[0].value, 0.25);
	}

	TEST(VST3HostTest, ChangesParametersDuringEdits) {
		HostRig rig("TestVST3.vst3");
		std::atomic<bool> stop{false};
		std::thread other([&] {
			while (!stop.load()) {
				rig.Do(TestPluginAct::Edit, 1, 0.25);
				rig.Do(TestPluginAct::Edit, 2, 0.75);
			}
		});
		u32 edits = 0;
		u32 wrong = 0;
		for (u32 i = 0; i < 2000 || edits == 0; ++i) {
			rig.Do(TestPluginAct::Shuffle);
			rig.plugin->Update();
			for (const PluginEvent& event : rig.plugin->TakeEvents()) {
				edits += event.kind == PluginEvent::Kind::Edit;
				wrong += event.kind == PluginEvent::Kind::Edit && event.value != (event.key == 1001 ? 0.25 : 0.75);
			}
		}
		stop = true;
		other.join();
		EXPECT_EQ(wrong, 0u);
	}

	TEST(VST3HostTest, WindowResizesBothWays) {
		RunHidden([&] {
			HostRig rig("TestVST3.vst3");
			ASSERT_TRUE(rig.plugin->OpenEditor({}));
			EditorWindow& window = *rig.plugin->GetWindow();
			EXPECT_EQ(rig.log->scale, window.GetScale());
			EXPECT_TRUE(IsResizable(window.GetHandle()));

			const EditorWindow::Scope scope(window);
			DragBottom(window.GetHandle(), 40);
			EXPECT_EQ(rig.log->viewWidth, 400);
			EXPECT_EQ(rig.log->viewHeight, 200);

			rig.plugin->CloseEditor();
			EditorOptions options;
			options.native = false;
			rig.log->scale = 0.0f;
			ASSERT_TRUE(rig.plugin->OpenEditor(options));
			EXPECT_EQ(rig.log->scale, 0.0f);
			EXPECT_EQ(rig.plugin->GetWindow()->GetScale(), 1.0f);
		});
	}

	HIDDEN_TEST(VST3HostTest, WindowIgnoresTextFields) {
		HostRig rig("TestVST3.vst3");
		ASSERT_TRUE(rig.plugin->OpenEditor({}));
		PumpMessages();
		rig.Do(TestPluginAct::AddField, 80, 20.0);
		// Linux waits after a resize
		for (u32 i = 0; i < 30; ++i) {
			PumpMessages();
			rig.plugin->IdleEditor();
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		EXPECT_EQ(rig.plugin->GetWindow()->GetSize(), (std::array<i32, 2>{320, 160}));
	}

	TEST(VST3HostTest, LastValueOfBlockApplies) {
		vst3::ValueQueue queue;
		queue.Begin(5);
		for (i32 i = 0; i < 40; ++i)
			queue.Add(i, i / 100.0);
		EXPECT_EQ(queue.GetCount(), 24u);
		EXPECT_EQ(queue.GetLast(), 0.39);
		queue.Begin(6);
		queue.Add(10, 0.5);
		queue.Add(4, 0.1);
		queue.Add(10, 0.6);
		EXPECT_EQ(queue.GetCount(), 2u);
		EXPECT_EQ(queue.GetLast(), 0.6);
	}

	TEST(PluginFileTest, ReportsLoadErrors) {
		Status status;
		EXPECT_EQ(OpenPlugin(MakeRef(VST2("Missing")), nullptr, 48000.0, false, status), nullptr);
		EXPECT_FALSE(status);
		EXPECT_FALSE(status.message.empty());
		EXPECT_EQ(OpenPlugin(MakeRef("Missing.vst3"), nullptr, 48000.0, false, status), nullptr);
		EXPECT_FALSE(status);
		EXPECT_EQ(OpenPlugin(MakeRef("TestVST3.vst3", "0123456789ABCDEF0123456789ABCDEF"), nullptr, 48000.0, false, status), nullptr);
		EXPECT_FALSE(status);
		PluginRef ref = MakeRef("TestVST3.vst3");
		ref.format = PluginFormat::VST2;
		EXPECT_EQ(OpenPlugin(ref, nullptr, 48000.0, false, status), nullptr);
		EXPECT_FALSE(status);
	}

	TEST(PluginFileTest, RecognizesFilesWithoutLoading) {
		EXPECT_EQ(InspectPluginFile(kPlugins / VST2("Crash")), PluginFileKind::VST2);
		EXPECT_EQ(InspectPluginFile(kPlugins / "TestVST3.vst3"), PluginFileKind::VST3);
		EXPECT_EQ(InspectPluginFile(kPlugins / "Bundle.vst3"), PluginFileKind::VST3);
		EXPECT_FALSE(IsLibraryLoaded(kPlugins / VST2("Crash")));
		EXPECT_EQ(InspectPluginFile(GetSystemLibrary()), PluginFileKind::None);
		EXPECT_EQ(InspectPluginFile(kPlugins / VST2("Missing")), PluginFileKind::None);

		std::string data;
		ASSERT_TRUE(ReadFile(kPlugins / VST2("TestVST2"), data));
		const usize header = MakeForeign(data);
		const std::filesystem::path path = std::filesystem::temp_directory_path() / VST2(std::format("MSDAWCoreTests{}", GetProcessNumber()));
		ASSERT_TRUE(WriteFileAtomic(path, data));
		EXPECT_EQ(InspectPluginFile(path), PluginFileKind::WrongArchitecture);
		data.resize(header);
		ASSERT_TRUE(WriteFileAtomic(path, data));
		EXPECT_EQ(InspectPluginFile(path), PluginFileKind::None);
		std::filesystem::remove(path);
	}

	TEST(ValueBoardTest, KeepsLastValues) {
		ValueBoard board;
		board.Resize(130);
		board.Set(3, 0.1);
		board.Set(129, 0.5);
		board.Set(3, 0.2);
		board.Set(500, 1.0);
		std::vector<std::pair<u32, f64>> taken;
		const auto take = [&] {
			taken.clear();
			board.Take([&](u32 index, f64 value) { taken.push_back({index, value}); });
		};
		take();
		EXPECT_EQ(taken, (std::vector<std::pair<u32, f64>>{{3, 0.2}, {129, 0.5}}));
		take();
		EXPECT_TRUE(taken.empty());

		std::thread writer([&] {
			for (u32 i = 1; i <= 200000; ++i)
				board.Set(i % 130, i);
		});
		std::vector<f64> last(130, 0.0);
		const auto follow = [&] { board.Take([&](u32 index, f64 value) { last[index] = value; }); };
		for (u32 i = 0; i < 2000; ++i)
			follow();
		writer.join();
		follow();
		for (u32 i = 0; i < 130; ++i)
			EXPECT_GT(last[i], 200000.0 - 131.0);
	}

	TEST(HeldNotesTest, EndsHeldNotes) {
		HeldNotes held;
		held.Follow(MIDIEvent::NoteOn(0, 60, 100, 1));
		held.Follow(MIDIEvent::NoteOn(0, 60, 100, 2));
		held.Follow({0, 0x93, 60, 100, -1});
		held.Follow({0, 0xB0, 64, 127, -1});
		held.Follow(MIDIEvent::NoteOff(50, 60, 1));
		std::vector<MIDIEvent> ends;
		held.Release([&](const MIDIEvent& end) { ends.push_back(end); });
		ASSERT_EQ(ends.size(), 2u);
		EXPECT_EQ(ends[0].status | ends[1].status, 0x80 | 0x83);
		for (const MIDIEvent& end : ends) {
			EXPECT_TRUE(end.IsNoteOff());
			EXPECT_EQ(end.frame, 0u);
			EXPECT_EQ(end.note, end.status == 0x80 ? 2 : -1);
		}
		ends.clear();
		held.Release([&](const MIDIEvent& end) { ends.push_back(end); });
		EXPECT_TRUE(ends.empty());
	}

	namespace {
		class HostStage {
		public:
			explicit HostStage(const std::string& file, const std::string& classID = {}) {
				Status status;
				instance = OpenPlugin(MakeRef(file, classID), nullptr, 48000.0, false, status);
				track = stage.song.AddTrack("Track");
				device = MakePluginDevice(instance->GetRef());
				stage.song.Apply([&](Draft& draft) { edits::InsertDevice(draft, track, 0, device); });
				stage.processors[device->id] = instance;
				const PluginExports exports(instance->GetRef());
				log = exports.log;
				act = exports.act;
			}

			Stage stage;
			std::shared_ptr<PluginInstance> instance;
			TrackID track;
			Ref<Device> device;
			TestPluginLog* log = nullptr;
			TestPluginDo act = nullptr;
		};
	}

	TEST(HostGraphTest, ResendsStoredValues) {
		HostStage host("TestVST3.vst3", kSynthID);
		Stage& stage = host.stage;
		stage.SetParam(host.device->id, 1001, 0.25);
		stage.Update();
		stage.Render(kBlockFrames);
		EXPECT_EQ(host.instance->GetValue(1), 0.25);
		host.instance->SetValue(1001, 0.9);
		PluginState state = host.instance->SaveState();
		host.instance->LoadState(state);
		host.log->valueCount = 0;
		stage.Render(2 * kBlockFrames);
		ASSERT_GE(host.log->valueCount, 1);
		EXPECT_EQ(host.log->values[host.log->valueCount - 1].id, 1001u);
		EXPECT_EQ(host.log->values[host.log->valueCount - 1].value, 0.25);
	}

	TEST(HostGraphTest, RemapsChangedParameters) {
		HostStage host("TestVST3.vst3", kSynthID);
		Stage& stage = host.stage;
		stage.SetParam(host.device->id, 1001, 0.25);
		stage.SetParam(host.device->id, 1003, 0.75);
		stage.Update();
		stage.Render(kBlockFrames);
		const DeviceRuntime* before = stage.compiler.FindDevice(host.device->id);
		EXPECT_EQ(before->applied.GetCount(), 5u);

		host.act(TestPluginAct::Shuffle, 0, 0.0);
		host.instance->Update();
		stage.Render(kBlockFrames);
		stage.Update();
		stage.Render(kBlockFrames);
		const DeviceRuntime* after = stage.compiler.FindDevice(host.device->id);
		ASSERT_EQ(after->applied.GetCount(), 4u);
		EXPECT_EQ(after->applied.Get(host.instance->FindParam(1001)), 0.25);
		EXPECT_EQ(after->applied.Get(host.instance->FindParam(1003)), 0.75);
		EXPECT_EQ(host.instance->GetValue(host.instance->FindParam(1003)), 0.75);
	}

	TEST(HostGraphTest, CompensatesLatency) {
		HostStage host(VST2("TestVST2"));
		Stage& stage = host.stage;
		stage.Update();
		EXPECT_EQ(stage.latency, 0u);
		host.act(TestPluginAct::SetLatency, 0, 200.0);
		host.instance->Update();
		stage.Update();
		EXPECT_EQ(stage.latency, 200u);
	}
}
