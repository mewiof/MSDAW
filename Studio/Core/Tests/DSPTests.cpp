#include "DSP/Delay.h"
#include "DSP/Halfband.h"
#include "DSP/Math.h"
#include "Devices/MIDIEvent.h"

#include <gtest/gtest.h>

namespace daw::test {
	TEST(DSP, RampReachesTargetOnTime) {
		dsp::Ramp ramp;
		ramp.Snap(1.0f);
		ramp.Aim(0.0f, 10);
		for (u32 i = 0; i < 9; ++i)
			EXPECT_GT(ramp.Next(), 0.0f);
		EXPECT_EQ(ramp.Next(), 0.0f);
		EXPECT_FALSE(ramp.IsMoving());
		ramp.Aim(1.0f, 4);
		ramp.Next();
		ramp.Next();
		ramp.Aim(0.0f, 4);
		EXPECT_LT(ramp.Next(), 0.5f);
	}

	static std::vector<f32> RunDelay(dsp::DelayLine& line, u32 delay, u32 frames, f32& next) {
		std::vector<f32> block(frames);
		for (f32& sample : block)
			sample = next++;
		std::vector<f32> right = block;
		line.Process(block.data(), right.data(), frames, delay);
		EXPECT_EQ(block, right);
		return block;
	}

	TEST(DSP, DelayLineLength) {
		dsp::DelayLine line(2, 1000);
		line.Reset();
		f32 next = 1.0f;
		RunDelay(line, 300, 256, next);
		const std::vector<f32> late = RunDelay(line, 300, 256, next);
		EXPECT_EQ(late[43], 0.0f);
		EXPECT_EQ(late[44], 1.0f);
		EXPECT_EQ(late[255], 212.0f);
	}

	TEST(DSP, LongerDelayHasNoGap) {
		auto line = std::make_shared<dsp::DelayLine>(2, 100);
		f32 next = 1.0f;
		for (u32 i = 0; i < 5; ++i)
			RunDelay(*line, 100, 256, next);
		auto second = std::make_shared<dsp::DelayLine>(2, 2000);
		second->Replace(line);
		auto third = std::make_shared<dsp::DelayLine>(2, 5000);
		third->Replace(second);
		const std::vector<f32> same = RunDelay(*third, 100, 256, next);
		EXPECT_EQ(same[0], 1281.0f - 100.0f);
		EXPECT_EQ(same[255], 1536.0f - 100.0f);
		const std::vector<f32> fading = RunDelay(*third, 200, 256, next);
		EXPECT_NEAR(fading[0], 1537.0f - 100.0f, 1.0f);
		EXPECT_EQ(fading[255], 1792.0f - 200.0f);
	}

	TEST(DSP, NewDelayLinePassesAudioUntilFilled) {
		dsp::DelayLine line(2, 1000);
		f32 next = 1.0f;
		std::vector<f32> all;
		for (u32 i = 0; i < 4; ++i) {
			const std::vector<f32> block = RunDelay(line, 600, 256, next);
			all.insert(all.end(), block.begin(), block.end());
		}
		EXPECT_EQ(all[767], 768.0f);
		EXPECT_NEAR(all[768], 769.0f, 3.0f);
		EXPECT_EQ(all[1023], 1024.0f - 600.0f);
		line.Reset();
		EXPECT_EQ(RunDelay(line, 600, 256, next).back(), 0.0f);
		line.Forget();
		const f32 first = next;
		EXPECT_EQ(RunDelay(line, 600, 256, next).front(), first);
	}

	TEST(DSP, UpAndDownsampleRoundTrips) {
		dsp::Halfband up;
		dsp::Halfband down;
		std::vector<f64> in(2000);
		std::vector<f64> out(2000);
		for (usize i = 0; i < in.size(); ++i) {
			in[i] = std::sin((f64)i * 0.3);
			f64 first = 0.0;
			f64 second = 0.0;
			up.Up(in[i], first, second);
			out[i] = down.Down(first, second);
		}
		for (usize i = 100; i < in.size(); ++i)
			ASSERT_NEAR(out[i], in[i - dsp::Halfband::kLatency], 1e-4) << i;
	}

	TEST(MIDIList, NoteOffsSortBeforeNoteOns) {
		MIDIList list;
		list.Add(MIDIEvent::NoteOn(10, 60, 100, 2));
		list.Add(MIDIEvent::NoteOn(5, 61, 100, 3));
		list.Add(MIDIEvent::NoteOff(10, 60, 1));
		list.Add(MIDIEvent::NoteOff(3, 62, 0));
		list.Sort();
		std::string order;
		for (const MIDIEvent& event : list.Get())
			order += std::to_string(event.note);
		EXPECT_EQ(order, "0312");
	}

	TEST(MIDIList, FullListRejectsEvents) {
		MIDIList list;
		for (u32 i = 0; i < MIDIList::kCapacity; ++i)
			ASSERT_TRUE(list.Add(MIDIEvent::NoteOn(0, 60, 100, 0)));
		EXPECT_FALSE(list.Add(MIDIEvent::NoteOn(0, 60, 100, 0)));
		EXPECT_EQ(list.GetSpace(), 0u);
	}
}
