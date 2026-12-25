#include "Edit/TakeEdits.h"
#include "SessionRig.h"

#include <gtest/gtest.h>

namespace daw::test {
	namespace {
		struct Takes : Song {
			TrackID track = AddTrack("Lead");

			ClipID Take(const std::vector<Note>& notes, f64 from) {
				return Apply([&](Draft& draft) { return edits::InsertTake(draft, track, notes, from); });
			}
			std::string Text() const { return Describe(*this, track); }
			std::string GetNotes(ClipID clip) const {
				std::string text;
				for (const Note& note : find::SequenceByID(*project, GetClip(clip).GetMIDI()->sequence)->notes)
					text += (text.empty() ? "" : " ") + std::format("{}@{:g}+{:g}", note.pitch, note.start, note.duration);
				return text;
			}
		};
	}

	TEST(TakeEdits, NewClipsOnlyFillGaps) {
		Takes song;
		song.AddMIDI(song.track, 0.0, 6.0);
		song.AddMIDI(song.track, 9.0, 3.0);
		const ClipID clip = song.Take({MakeNote(6.5, 0.5, 64)}, 6.0);
		EXPECT_EQ(song.Text(), "0-6 6-8 9-12");
		EXPECT_EQ(song.GetNotes(clip), "64@0.5+0.5");
		EXPECT_EQ(song.GetClip(clip).name, "Lead");
		EXPECT_NE(song.Take({MakeNote(8.5, 3.0, 65)}, 8.5), clip);
		EXPECT_EQ(song.Text(), "0-6 6-8 8-9 9-12");
	}

	TEST(TakeEdits, NotesLandInClipUnderThem) {
		Takes song;
		const ClipID a = song.AddMIDI(song.track, 0.0, 4.0, {MakeNote(0.0, 1.0, 40)});
		const ClipID b = song.AddMIDI(song.track, 4.0, 4.0, {MakeNote(3.0, 1.0, 50)});
		EXPECT_EQ(song.Take({MakeNote(1.0, 0.5, 60), MakeNote(3.99, 0.51, 61), MakeNote(5.0, 1.0, 62)}, 0.0), a);
		EXPECT_EQ(song.Text(), "0-4 4-8");
		EXPECT_EQ(song.GetNotes(a), "40@0+1 60@1+0.5");
		EXPECT_EQ(song.GetNotes(b), "61@0+0.5 62@1+1 50@3+1");
	}

	TEST(TakeEdits, ClipGrowsUpToNextOne) {
		Takes song;
		const ClipID clip = song.AddMIDI(song.track, 0.0, 4.0);
		EXPECT_EQ(song.Take({MakeNote(3.5, 0.52)}, 2.0), clip);
		EXPECT_EQ(song.Text(), "0-4");
		EXPECT_EQ(song.Take({MakeNote(5.0)}, 2.0), clip);
		EXPECT_EQ(song.Text(), "0-8");
		song.AddMIDI(song.track, 10.0, 2.0);
		EXPECT_EQ(song.Take({MakeNote(9.0)}, 7.0), clip);
		EXPECT_EQ(song.Text(), "0-10 10-12");
	}

	TEST(TakeEdits, HiddenNotesStayHidden) {
		Takes song;
		const ClipID clip = song.AddMIDI(song.track, 0.0, 8.0, {MakeNote(0.0), MakeNote(6.0)});
		song.Apply([&](Draft& draft) { edits::ResizeClipRight(draft, clip, 4.0, clips::kMinLength); });
		EXPECT_NE(song.Take({MakeNote(5.0)}, 2.0), clip);
		EXPECT_EQ(song.Text(), "0-4 4-8");
	}

	TEST(TakeEdits, OnlyAudioUnderNotesIsCut) {
		Takes song;
		song.AddAudio(song.track, 0.0, 0.0, 1.0);
		song.AddAudio(song.track, 6.0, 0.0, 2.0);
		song.Take({MakeNote(4.5, 0.5)}, 2.0);
		EXPECT_EQ(song.Text(), "0-2 2-6 6-10");
		song.Take({MakeNote(8.5, 0.5)}, 8.0);
		EXPECT_EQ(song.Text(), "0-2 2-6 6-8 8-12");
	}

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

	TEST_F(RecorderTest, HeldNoteEndsAtStop) {
		ProjectView& view = rig.GetDocument().view;
		view.loopEnabled = true;
		view.loopEnd = 8.0;
		Begin();
		RunTo(7.0);
		while (rig.session.GetEngine().GetBeat() > 6.0)
			rig.Tick();
		RunTo(1.0);
		Press(60);
		RunTo(2.0);
		rig.session.Pause();
		ASSERT_EQ(GetNotes().size(), 1u);
		EXPECT_NEAR(GetNotes()[0].start, 1.0, kPicture);
		EXPECT_NEAR(GetNotes()[0].duration, 1.0, kPicture);
	}

	TEST_F(RecorderTest, LoopStartKeepsItsNotes) {
		ProjectView& view = rig.GetDocument().view;
		view.loopEnabled = true;
		view.loopEnd = 4.0;
		Begin();
		f64 last = 0.0;
		while (rig.session.GetEngine().GetBeat() >= last) {
			last = rig.session.GetEngine().GetBeat();
			rig.seconds += 1.0 / 60.0;
			Press(60);
			Lift(60);
			rig.seconds -= 1.0 / 60.0;
			rig.Tick();
		}
		RunTo(1.0);
		rig.session.Pause();
		ASSERT_EQ(find::TrackByID(rig.Get(), track)->clips.size(), 1u);
		EXPECT_EQ(GetClip().GetMIDI()->length, 4.0);
		EXPECT_LT(GetNotes().back().GetEnd(), 4.0 + kPicture);
		for (const Note& note : GetNotes())
			EXPECT_LT(note.duration, kPicture + edits::kShortestTaken);
	}

	TEST_F(RecorderTest, JumpStartsNewClip) {
		rig.Apply([&](Draft& draft) { return edits::AddMIDIClip(draft, track, 16.0, 8.0, "Verse", {MakeNote(0.0)}); });
		Begin();
		RunTo(1.0);
		Press(60);
		RunTo(1.5);
		rig.session.GetEngine().Seek(48.0);
		RunTo(49.0);
		Press(62);
		RunTo(50.0);
		rig.session.StopRecording();
		ASSERT_EQ(find::TrackByID(rig.Get(), track)->clips.size(), 3u);
		EXPECT_EQ(GetClip(0).start, 0.0);
		EXPECT_NEAR(GetNotes(0)[0].duration, 0.5, kPicture);
		EXPECT_EQ(GetClip(1).GetMIDI()->length, 8.0);
		EXPECT_EQ(GetClip(2).start, 48.0);
		EXPECT_EQ(GetClip(2).GetMIDI()->length, 4.0);
	}

	TEST_F(RecorderTest, SaveTakesNotes) {
		const std::filesystem::path path = rig.folder / "Song.msdaw";
		ASSERT_TRUE(rig.session.Save(path));
		Begin();
		RunTo(1.0);
		EXPECT_FALSE(rig.session.IsModified());
		Press(60);
		RunTo(2.0);
		EXPECT_TRUE(rig.session.IsModified());
		EXPECT_FALSE(rig.GetDocument().IsModified());
		ASSERT_TRUE(rig.session.Save(path));
		EXPECT_TRUE(rig.session.GetRecorder().IsRecording());
		EXPECT_TRUE(rig.session.IsModified());
		ProjectFile file;
		ASSERT_TRUE(LoadProject(path, file));
		ASSERT_EQ(file.project->tracks[0]->clips.size(), 1u);
		EXPECT_EQ(file.project->sequences.back()->notes.size(), 1u);

		Press(62);
		RunTo(3.0);
		rig.session.StopRecording();
		EXPECT_TRUE(rig.session.IsModified());
		EXPECT_EQ(GetNotes().size(), 2u);
		ASSERT_TRUE(rig.session.Save(path));
		EXPECT_FALSE(rig.session.IsModified());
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
