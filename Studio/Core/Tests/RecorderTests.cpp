#include "SessionRig.h"

#include <gtest/gtest.h>

namespace daw::test {
	namespace {
		struct RecorderTest : ::testing::Test {
			SessionRig rig;
			TrackID track = rig.AddTrack("Lead");

			void Press(u8 pitch, u8 velocity = 100) { rig.session.Record({MIDIEvent::NoteOn(0, pitch, velocity, -1), rig.seconds}); }
			void Lift(u8 pitch) { rig.session.Record({MIDIEvent::NoteOff(0, pitch, -1), rig.seconds}); }
			void RunTo(f64 beat) {
				while (rig.session.GetEngine().GetBeat() < beat)
					rig.Tick();
			}
			void Begin(f64 beat = 0.0) {
				rig.Tick();
				rig.session.SetMarker(beat);
				ASSERT_TRUE(rig.session.StartRecording(track));
			}
			const Clip& GetClip(usize index = 0) { return *find::TrackByID(rig.Get(), track)->clips[index]; }
			const std::vector<Note>& GetNotes(usize index = 0) { return find::SequenceByID(rig.Get(), GetClip(index).GetMIDI()->sequence)->notes; }
		};
		constexpr f64 kPicture = 2.0 / 60.0;
	}

	TEST_F(RecorderTest, NotesBecomeClip) {
		const usize step = rig.GetStep();
		Begin(4.0);
		RunTo(5.0);
		Press(60, 90);
		RunTo(5.5);
		Press(64, 70);
		RunTo(6.0);
		Lift(60);
		RunTo(7.0);
		rig.session.Pause();
		EXPECT_FALSE(rig.session.GetRecorder().IsRecording());
		ASSERT_EQ(rig.GetStep(), step + 1);
		EXPECT_EQ(GetClip().start, 4.0);
		EXPECT_EQ(GetClip().GetMIDI()->length, 4.0);
		const std::vector<Note>& notes = GetNotes();
		ASSERT_EQ(notes.size(), 2u);
		EXPECT_NEAR(notes[0].start, 1.0, kPicture);
		EXPECT_NEAR(notes[0].duration, 1.0, kPicture);
		EXPECT_EQ(notes[0].pitch, 60);
		EXPECT_EQ(notes[0].velocity, 90);
		EXPECT_NEAR(notes[1].start, 1.5, kPicture);
		EXPECT_NEAR(notes[1].duration, 1.5, kPicture);
		EXPECT_EQ(notes[1].pitch, 64);
		rig.GetDocument().Undo();
		EXPECT_TRUE(find::TrackByID(rig.Get(), track)->clips.empty());
	}

	TEST_F(RecorderTest, NoNotesNoClip) {
		const usize step = rig.GetStep();
		Begin();
		RunTo(2.0);
		EXPECT_FALSE(rig.session.StopRecording());
		EXPECT_TRUE(rig.session.GetEngine().IsPlaying());
		EXPECT_EQ(rig.GetStep(), step);
		Press(60);
		rig.session.Stop();
		EXPECT_EQ(rig.GetStep(), step);
	}

	TEST_F(RecorderTest, RecordsIntoExistingClip) {
		const ClipID under = rig.Apply([&](Draft& draft) {
			const ClipID id = edits::AddMIDIClip(draft, track, 2.0, 2.0, "Part", {{{}, 1.0, 0.5, 40, 80}});
			draft.EditClip(id)->GetMIDI()->offset = 1.0;
			return id;
		});
		Begin(2.0);
		RunTo(3.0);
		Press(50);
		RunTo(3.5);
		Lift(50);
		RunTo(5.0);
		Press(52);
		RunTo(5.5);
		Lift(52);
		EXPECT_EQ(rig.session.StopRecording(), under);
		ASSERT_EQ(find::TrackByID(rig.Get(), track)->clips.size(), 1u);
		EXPECT_EQ(GetClip().start, 2.0);
		EXPECT_EQ(GetClip().GetMIDI()->length, 6.0);
		const std::vector<Note>& notes = GetNotes();
		ASSERT_EQ(notes.size(), 3u);
		EXPECT_EQ(notes[0].pitch, 40);
		EXPECT_NEAR(notes[1].start, 2.0, kPicture);
		EXPECT_NEAR(notes[2].start, 4.0, kPicture);
	}

	TEST_F(RecorderTest, LoopPassesAddNotes) {
		ProjectView& view = rig.GetDocument().view;
		view.loopEnabled = true;
		view.loopStart = 4.0;
		view.loopEnd = 8.0;
		Begin(6.0);
		RunTo(7.0);
		Press(60);
		while (rig.session.GetEngine().GetBeat() > 6.0)
			rig.Tick();
		RunTo(5.0);
		Lift(60);
		Press(67);
		RunTo(5.5);
		Lift(67);
		rig.session.Pause();
		EXPECT_EQ(GetClip().start, 4.0);
		const std::vector<Note>& notes = GetNotes();
		ASSERT_EQ(notes.size(), 2u);
		EXPECT_EQ(notes[0].pitch, 67);
		EXPECT_NEAR(notes[0].start, 1.0, kPicture);
		EXPECT_EQ(notes[1].pitch, 60);
		EXPECT_NEAR(notes[1].start, 3.0, kPicture);
		EXPECT_NEAR(notes[1].duration, 1.0, kPicture);
	}

	TEST_F(RecorderTest, GroupsCantRecord) {
		const TrackID group = rig.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {track}); });
		EXPECT_FALSE(rig.session.StartRecording(group));
		EXPECT_FALSE(rig.session.StartRecording({}));
		EXPECT_FALSE(rig.session.GetEngine().IsPlaying());
		Begin();
		rig.Tick();
		Press(60);
		rig.Tick();
		const usize step = rig.GetStep();
		rig.Apply([&](Draft& draft) { edits::RemoveTracks(draft, {track}); });
		rig.session.Pause();
		EXPECT_EQ(rig.GetStep(), step + 1);
	}

	TEST(MIDIInputTest, PlaysIntoSetTrack) {
		SessionRig rig;
		const TrackID first = rig.AddTrack("First");
		const TrackID second = rig.AddTrack("Second");
		const DeviceID one = rig.AddPlugin(first, VST2("Synth"));
		const DeviceID two = rig.AddPlugin(second, VST2("Notes"));
		rig.Settle();
		const TestPluginLog& low = *PluginExports(rig.GetPlugin(one).GetRef()).log;
		const TestPluginLog& high = *PluginExports(rig.GetPlugin(two).GetRef()).log;
		AudioEngine& engine = rig.session.GetEngine();
		const i32 before[] = {low.eventCount, high.eventCount};
		engine.SetInputTrack(first);
		std::thread([&] { engine.PlayInput({0, 0x90, 60, 100, -1}); }).join();
		rig.Tick();
		ASSERT_EQ(low.eventCount, before[0] + 1);
		EXPECT_EQ(low.events[before[0]].data1, 60);
		EXPECT_EQ(low.events[before[0]].data2, 100);
		engine.SetInputTrack(second);
		engine.PlayInput({0, 0x90, 64, 90, -1});
		engine.PlayInput({0, 0x80, 60, 0, -1});
		rig.Tick();
		ASSERT_EQ(low.eventCount, before[0] + 2);
		EXPECT_EQ(low.events[before[0] + 1].status & 0xF0, 0x80);
		ASSERT_EQ(high.eventCount, before[1] + 1);
		EXPECT_EQ(high.events[before[1]].data1, 64);
	}

	TEST(MIDIInputTest, ListsDevices) {
		std::vector<MIDIEvent> events;
		MIDIInput input([&](const MIDIEvent& event) { events.push_back(event); });
		const std::vector<std::string> devices = MIDIInput::GetDevices();
		input.SetIgnored(devices);
		EXPECT_TRUE(input.GetOpen().empty());
		EXPECT_TRUE(input.Take().empty());
	}
}
