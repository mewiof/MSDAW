#include "Build.h"
#include "Edit/ClipEdits.h"
#include "Edit/CurveEdits.h"
#include "Edit/NoteEdits.h"

#include <gtest/gtest.h>

namespace daw::test {
	using namespace edits;

	struct Notes : Song {
		TrackID track = AddTrack();
		SequenceID sequence;

		explicit Notes(std::vector<Note> notes) {
			const ClipID clip = AddMIDI(track, 0.0, 16.0, std::move(notes));
			sequence = GetClip(clip).GetMIDI()->sequence;
		}

		const std::vector<Note>& Get() const { return find::SequenceByID(*project, sequence)->notes; }
		NoteIDs All() const {
			NoteIDs ids;
			for (const Note& note : Get())
				ids.push_back(note.id);
			return ids;
		}
		std::string Text() const {
			std::string text;
			for (const Note& note : Get())
				text += (text.empty() ? "" : " ") + std::format("{}@{:g}+{:g}", note.pitch, note.start, note.duration);
			return text;
		}
	};

	TEST(NoteEdits, NotesStaySortedByStart) {
		Notes notes({MakeNote(0.0), MakeNote(2.0)});
		notes.Apply([&](Draft& draft) { AddNote(draft, notes.sequence, MakeNote(1.0, 0.0, 64)); });
		EXPECT_EQ(notes.Text(), std::format("60@0+1 64@1+{:g} 60@2+1", kMinNoteLength));
		notes.Apply([&](Draft& draft) { MoveNotes(draft, notes.sequence, {notes.Get()[0].id}, 5.0, 0); });
		EXPECT_EQ(notes.Get().back().start, 5.0);
	}

	TEST(NoteEdits, BlockStopsAtEdges) {
		Notes notes({MakeNote(1.0, 1.0, 120), MakeNote(2.0, 1.0, 100)});
		notes.Apply([&](Draft& draft) { MoveNotes(draft, notes.sequence, notes.All(), -5.0, 20); });
		EXPECT_EQ(notes.Text(), "127@0+1 107@1+1");
		notes.Apply([&](Draft& draft) { MoveNotes(draft, notes.sequence, notes.All(), 0.0, -200); });
		EXPECT_EQ(notes.Text(), "20@0+1 0@1+1");
	}

	TEST(NoteEdits, LengthsHaveMinimum) {
		Notes notes({MakeNote(0.0, 1.0), MakeNote(1.0, 0.1), MakeNote(2.0, 2.0)});
		notes.Apply([&](Draft& draft) { ResizeNotes(draft, notes.sequence, notes.All(), -1.5, 0.25); });
		EXPECT_EQ(notes.Text(), "60@0+0.25 60@1+0.1 60@2+0.5");
	}

	TEST(NoteEdits, EndsStayOnLargeGrid) {
		Notes notes({MakeNote(2.0, 8.0)});
		notes.Apply([&](Draft& draft) { ResizeNotes(draft, notes.sequence, notes.All(), -6.0, 4.0); });
		EXPECT_EQ(notes.Text(), "60@2+2");
		notes.Apply([&](Draft& draft) { ResizeNotes(draft, notes.sequence, notes.All(), -4.0, 4.0); });
		EXPECT_EQ(notes.Text(), "60@2+2");
		notes.Apply([&](Draft& draft) { ResizeNotesLeft(draft, notes.sequence, notes.All(), 2.0, 4.0); });
		EXPECT_EQ(notes.Text(), "60@2+2");
		notes.Apply([&](Draft& draft) { ResizeNotes(draft, notes.sequence, notes.All(), -4.0); });
		EXPECT_EQ(notes.Text(), std::format("60@2+{:g}", kMinNoteLength));
	}

	TEST(NoteEdits, StartResizeKeepsEnd) {
		Notes notes({MakeNote(1.0, 1.0), MakeNote(2.0, 0.25)});
		notes.Apply([&](Draft& draft) { ResizeNotesLeft(draft, notes.sequence, notes.All(), 0.5, 0.25); });
		EXPECT_EQ(notes.Text(), "60@1.5+0.5 60@2+0.25");
		notes.Apply([&](Draft& draft) { ResizeNotesLeft(draft, notes.sequence, notes.All(), -5.0); });
		EXPECT_EQ(notes.Text(), "60@0+2 60@0+2.25");
	}

	TEST(NoteEdits, SetsVelocityPerNote) {
		Notes notes({MakeNote(0.0), MakeNote(1.0), MakeNote(2.0)});
		const NoteIDs all = notes.All();
		const u8 before = notes.Get()[1].velocity;
		notes.Apply([&](Draft& draft) { SetVelocities(draft, notes.sequence, {{all[0], 20}, {all[2], 0}}); });
		EXPECT_EQ(notes.Get()[0].velocity, 20);
		EXPECT_EQ(notes.Get()[1].velocity, before);
		EXPECT_EQ(notes.Get()[2].velocity, 1);
	}

	TEST(NoteEdits, VelocityClamps) {
		Notes notes({MakeNote(0.0, 1.0, 60, 120), MakeNote(1.0, 1.0, 60, 10)});
		notes.Apply([&](Draft& draft) { OffsetVelocity(draft, notes.sequence, notes.All(), 20); });
		EXPECT_EQ(notes.Get()[0].velocity, 127);
		EXPECT_EQ(notes.Get()[1].velocity, 30);
		notes.Apply([&](Draft& draft) { OffsetVelocity(draft, notes.sequence, notes.All(), -200); });
		EXPECT_EQ(notes.Get()[0].velocity, 1);
	}

	TEST(NoteEdits, QuantizeStrength) {
		Notes notes({MakeNote(0.1), MakeNote(0.9)});
		notes.Apply([&](Draft& draft) { QuantizeNotes(draft, notes.sequence, notes.All(), 0.5, 0.5); });
		EXPECT_NEAR(notes.Get()[0].start, 0.05, 1e-12);
		EXPECT_NEAR(notes.Get()[1].start, 0.95, 1e-12);
		notes.Apply([&](Draft& draft) { QuantizeNotes(draft, notes.sequence, notes.All(), 0.5, 1.0, 0.25); });
		EXPECT_NEAR(notes.Get()[0].start, 0.25, 1e-12);
	}

	TEST(NoteEdits, LegatoReachesNextStart) {
		Notes notes({MakeNote(0.0, 0.1, 60), MakeNote(0.0, 0.1, 64), MakeNote(1.5, 0.1, 60), MakeNote(4.0, 0.5, 60)});
		notes.Apply([&](Draft& draft) { MakeLegato(draft, notes.sequence, notes.All()); });
		EXPECT_EQ(notes.Text(), "60@0+1.5 64@0+1.5 60@1.5+2.5 60@4+0.5");
	}

	TEST(NoteEdits, CopiesKeepShape) {
		Notes notes({MakeNote(1.0, 0.5, 60), MakeNote(1.75, 0.5, 67)});
		const std::vector<Note> copied = CopyNotes(*find::SequenceByID(*notes.project, notes.sequence), notes.All());
		notes.Apply([&](Draft& draft) { PasteNotes(draft, notes.sequence, copied, 8.0); });
		EXPECT_EQ(notes.Text(), "60@1+0.5 67@1.75+0.5 60@8+0.5 67@8.75+0.5");
		const NoteIDs copies = notes.Apply([&](Draft& draft) { return DuplicateNotes(draft, notes.sequence, {notes.Get()[0].id, notes.Get()[1].id}, 1.0); });
		EXPECT_EQ(copies.size(), 2u);
		EXPECT_EQ(notes.Get()[2].start, 3.0);
	}

	struct Automated : Song {
		TrackID track = AddTrack();
		ParamRef volume = {track, (ParamKey)MixerParam::Volume, "Volume"};
		ValueRange range = {-60.0, 6.0};

		PointIDs Add(std::vector<std::pair<f64, f64>> points) {
			PointIDs ids;
			Apply([&](Draft& draft) {
				for (const auto& [beat, value] : points)
					ids.push_back(AddPoint(draft, volume, beat, value));
			});
			return ids;
		}
		std::string Text() const {
			const Curve* curve = FindCurve(*project, volume);
			if (!curve)
				return "none";
			std::string text;
			for (const CurvePoint& point : curve->points)
				text += (text.empty() ? "" : " ") + std::format("{:g}:{:g}", point.beat, point.value);
			return text;
		}
	};

	TEST(CurveEdits, CurveExistsWhileItHasPoints) {
		Automated song;
		EXPECT_EQ(song.Text(), "none");
		const PointIDs ids = song.Add({{4.0, -6.0}, {1.0, 0.0}});
		EXPECT_EQ(song.Text(), "1:0 4:-6");
		song.Apply([&](Draft& draft) { DeletePoints(draft, song.volume, ids); });
		EXPECT_EQ(song.Text(), "none");
		EXPECT_TRUE(song.GetTrack(song.track).curves.empty());
	}

	TEST(CurveEdits, PointReplacesPointOnSameBeat) {
		Automated song;
		song.Add({{1.0, 0.0}, {1.0, -3.0}});
		EXPECT_EQ(song.Text(), "1:-3");
	}

	TEST(CurveEdits, MovedPointsRemovePassedPoints) {
		Automated song;
		const PointIDs ids = song.Add({{0.0, 0.0}, {1.0, -10.0}, {2.0, -20.0}, {5.0, -30.0}});
		song.Apply([&](Draft& draft) { MovePoints(draft, song.volume, {ids[1]}, 2.0, -100.0, song.range); });
		EXPECT_EQ(song.Text(), "0:0 3:-60 5:-30");
		song.Apply([&](Draft& draft) { MovePoints(draft, song.volume, {ids[0], ids[1]}, -4.0, 5.0, song.range); });
		EXPECT_EQ(song.Text(), "0:5 3:-55 5:-30");
	}

	TEST(CurveEdits, StepKeepsItsOtherSide) {
		Automated song;
		const PointIDs ids = song.Add({{0.0, -20.0}, {4.0, -20.0}, {5.0, 0.0}, {8.0, 0.0}});
		song.Apply([&](Draft& draft) { Draft::Own(draft.EditTrack(song.track)->curves[0]).points[2].beat = 4.0; });
		const Ref<Project> step = song.project;
		song.Apply([&](Draft& draft) { MovePoints(draft, song.volume, {ids[2]}, 1.0, 0.0, song.range); });
		EXPECT_EQ(song.Text(), "0:-20 4:-20 5:0 8:0");
		song.project = step;
		song.Apply([&](Draft& draft) { MovePoints(draft, song.volume, {ids[1]}, -1.0, 0.0, song.range); });
		EXPECT_EQ(song.Text(), "0:-20 3:-20 4:0 8:0");
	}

	TEST(CurveEdits, DuplicateUsesSelectionSpan) {
		Automated song;
		const PointIDs ids = song.Add({{1.0, 0.0}, {2.0, -10.0}, {3.0, -20.0}, {4.5, -5.0}});
		song.Apply([&](Draft& draft) { DuplicatePoints(draft, song.volume, {ids[0], ids[1], ids[2]}, 0.25); });
		EXPECT_EQ(song.Text(), "1:0 2:-10 3:0 4:-10 5:-20");
		Automated single;
		const PointIDs one = single.Add({{1.0, 0.0}});
		single.Apply([&](Draft& draft) { DuplicatePoints(draft, single.volume, one, 0.25); });
		EXPECT_EQ(single.Text(), "1:0 1.25:0");
	}

	TEST(CurveEdits, FlipsMirrorShape) {
		Automated song;
		const PointIDs ids = song.Add({{0.0, 0.0}, {1.0, -10.0}, {4.0, -30.0}});
		song.Apply([&](Draft& draft) { SetTension(draft, song.volume, ids[0], 0.5f); });
		const Curve before = *FindCurve(*song.project, song.volume);
		song.Apply([&](Draft& draft) { FlipBeats(draft, song.volume, ids); });
		const Curve& backwards = *FindCurve(*song.project, song.volume);
		for (f64 beat = 0.0; beat <= 4.0; beat += 0.125)
			EXPECT_NEAR(curves::Evaluate(backwards.points, beat), curves::Evaluate(before.points, 4.0 - beat), 1e-6) << beat;
		song.Apply([&](Draft& draft) { FlipBeats(draft, song.volume, ids); });
		song.Apply([&](Draft& draft) { FlipValues(draft, song.volume, ids); });
		const Curve& upside = *FindCurve(*song.project, song.volume);
		for (f64 beat = 0.0; beat <= 4.0; beat += 0.125)
			EXPECT_NEAR(curves::Evaluate(upside.points, beat), -30.0 - curves::Evaluate(before.points, beat), 1e-6) << beat;
	}

	TEST(CurveEdits, PasteClearsSpanAndClamps) {
		Automated song;
		const PointIDs ids = song.Add({{1.0, -50.0}, {2.0, 0.0}, {9.0, -1.0}});
		const std::vector<CurvePoint> copied = CopyPoints(*FindCurve(*song.project, song.volume), {ids[0], ids[1]});
		const ParamRef pan = {song.track, (ParamKey)MixerParam::Pan, "Pan"};
		song.Apply([&](Draft& draft) {
			AddPoint(draft, pan, 4.5, 0.3);
			AddPoint(draft, pan, 6.0, 0.5);
			PastePoints(draft, pan, copied, 4.0, {-1.0, 1.0});
		});
		const Curve& curve = *FindCurve(*song.project, pan);
		ASSERT_EQ(curve.points.size(), 3u);
		EXPECT_EQ(curve.points[0].value, -1.0);
		EXPECT_EQ(curve.points[1].beat, 5.0);
		EXPECT_EQ(curve.points[2].beat, 6.0);
	}

	TEST(CurveEdits, DevicesAndChainsHaveAutomation) {
		Automated song;
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		const ChainID chain = song.GetDevice(rack).GetRack()->chains[0]->id;
		const DeviceID phaser = song.AddDevice(chain, "Phaser");
		song.Apply([&](Draft& draft) {
			AddPoint(draft, {rack, 0, "Macro 1"}, 1.0, 64.0);
			AddPoint(draft, {chain, 0, "Volume"}, 1.0, -6.0);
			AddPoint(draft, {phaser, 2, ""}, 1.0, 0.5);
		});
		EXPECT_EQ(song.GetDevice(rack).curves.size(), 1u);
		EXPECT_EQ(find::ChainByID(*song.project, chain).chain->curves.size(), 1u);
		EXPECT_EQ(song.GetDevice(phaser).curves.size(), 1u);
	}

	TEST(NoteEdits, CollectsNotesOfClips) {
		Song song;
		const TrackID track = song.AddTrack();
		const ClipID first = song.AddMIDI(track, 4.0, 4.0, {MakeNote(0.0, 1.0, 60), MakeNote(1.0, 1.0, 62), MakeNote(3.0, 9.0, 64), MakeNote(5.0, 1.0, 65)});
		const ClipID second = song.AddMIDI(track, 10.0, 2.0, {MakeNote(0.5, 0.5, 70)});
		song.Apply([&](Draft& draft) { ResizeClipLeft(draft, first, 4.5, clips::kMinLength); });
		const auto text = [&](const std::vector<ClipID>& ids) {
			std::string notes;
			for (const Note& note : CollectNotes(*song.project, ids))
				notes += std::format("{}@{:g}+{:g} ", note.pitch, note.start, note.duration);
			return notes;
		};
		EXPECT_EQ(text({first}), "62@0.5+1 64@2.5+1 ");
		EXPECT_EQ(text({second, first}), "62@0.5+1 64@2.5+1 70@6+0.5 ");
		EXPECT_EQ(text({}), "");
	}
}
