#include "Build.h"
#include "Edit/CurveEdits.h"
#include "Screen/ClipDrag.h"

#include <gtest/gtest.h>

namespace daw::test {
	using namespace edits;

	namespace {
		struct DragSong : Song {
			TrackID track = AddTrack("A");

			std::string Resize(const ClipIDs& clips, ClipID held, bool left, f64 beats, f64 step) const {
				Song copy = *this;
				copy.Apply([&](Draft& draft) { screen::ResizeClips(draft, clips, held, left, beats, step); });
				return Describe(copy, track);
			}
			LaneLayout GetLanes(const ProjectView& view = {}) const { return LaneLayout(*project, view, {}); }
		};
	}

	TEST(ClipResize, SelectedNeighborsStay) {
		DragSong song;
		const ClipID a = song.AddMIDI(song.track, 0.0, 4.0);
		const ClipID b = song.AddMIDI(song.track, 4.0, 4.0);
		const ClipID c = song.AddMIDI(song.track, 8.0, 4.0);
		EXPECT_EQ(song.Resize({a, b, c}, c, false, 5.0, 1.0), "0-4 4-8 8-17");
		EXPECT_EQ(song.Resize({b, a}, b, false, 5.0, 1.0), "0-4 4-13");
		EXPECT_EQ(song.Resize({a, b, c}, a, false, -1.0, 1.0), "0-3 4-7 8-11");
		EXPECT_EQ(song.Resize({c, b, a}, c, true, 1.0, 1.0), "1-4 5-8 9-12");
		EXPECT_EQ(song.Resize({a}, a, false, 2.0, 1.0), "0-6 6-8 8-12");
		song.Apply([&](Draft& draft) { draft.EditClip(b)->GetMIDI()->offset = 3.0; });
		EXPECT_EQ(song.Resize({a, b}, b, true, -2.0, 1.0), "0-4 4-8 8-12");
		EXPECT_EQ(song.Resize({b}, b, true, -2.0, 1.0), "0-2 2-8 8-12");
	}

	TEST(ClipResize, EdgesStayOnLargeGrid) {
		DragSong song;
		const ClipID clip = song.AddMIDI(song.track, 2.0, 8.0);
		EXPECT_EQ(song.Resize({clip}, clip, false, -6.0, 4.0), "2-4");
		EXPECT_EQ(song.Resize({clip}, clip, false, -100.0, 4.0), "2-4");
		EXPECT_EQ(song.Resize({clip}, clip, false, -3.0, 4.0), "2-8");
		EXPECT_EQ(song.Resize({clip}, clip, true, 100.0, 4.0), "8-10");
		EXPECT_EQ(song.Resize({clip}, clip, false, -100.0, 0.0), std::format("2-{:g}", 2.0 + clips::kMinLength));
	}

	TEST(ClipResize, ShortClipsDontGrowInwards) {
		DragSong song;
		song.AddMIDI(song.track, 0.0, 0.25);
		const ClipID slice = song.AddMIDI(song.track, 0.25, 0.25, {MakeNote(0.0)});
		song.AddMIDI(song.track, 0.5, 0.25);
		song.Apply([&](Draft& draft) { draft.EditClip(slice)->GetMIDI()->offset = 0.25; });
		EXPECT_EQ(song.Resize({slice}, slice, false, -0.05, 0.5), "0-0.25 0.25-0.5 0.5-0.75");
		EXPECT_EQ(song.Resize({slice}, slice, true, 0.05, 0.5), "0-0.25 0.25-0.5 0.5-0.75");
		song.Apply([&](Draft& draft) { ResizeClipRight(draft, slice, 0.2, 0.5); });
		EXPECT_EQ(Describe(song, song.track), "0-0.25 0.25-0.5 0.5-0.75");
	}

	TEST(ClipDrag, HiddenClipComesBack) {
		DragSong song;
		const TrackID low = song.AddTrack("Low");
		const TrackID last = song.AddTrack("Last");
		const TrackID extra = song.AddTrack("Extra");
		const ClipID hidden = song.AddMIDI(low, 0.0, 4.0);
		const ClipID held = song.AddMIDI(last, 0.0, 4.0);
		ProjectView view;
		view.tracks[song.Apply([&](Draft& draft) { return GroupTracks(draft, {song.track, low}); })].folded = true;
		const LaneLayout lanes = song.GetLanes(view);
		ClipDrag drag(*song.project, {held, hidden}, held);
		drag.MoveTo(*song.project, lanes, 0.0, 1.0, extra);
		EXPECT_EQ(drag.GetItems()[0].track, last);
		EXPECT_EQ(drag.GetItems()[1].track, extra);
		drag.MoveTo(*song.project, lanes, 0.0, 1.0, last);
		EXPECT_EQ(drag.GetItems()[0].track, low);
		EXPECT_FALSE(drag.HasMoved());
	}

	TEST(ClipDrag, CopiesLandWhereShown) {
		DragSong song;
		const TrackID b = song.AddTrack("B");
		const TrackID c = song.AddTrack("C");
		const TrackID d = song.AddTrack("D");
		song.Apply([&](Draft& draft) { return GroupTracks(draft, {b, c}); });
		const ClipID first = song.AddMIDI(b, 0.0, 2.0);
		const ClipID second = song.AddMIDI(c, 3.0, 2.0);
		ClipDrag drag(*song.project, {second, first}, second);
		drag.MoveTo(*song.project, song.GetLanes(), 10.0, 1.0, d);
		EXPECT_EQ(drag.GetItems()[0].original, song.GetTrack(b).clips[0]);
		EXPECT_EQ(song.Apply([&](Draft& draft) { return drag.Drop(draft, true); }).size(), 2u);
		EXPECT_EQ(Describe(song, b), "0-2");
		EXPECT_EQ(Describe(song, c), "3-5 10-12");
		EXPECT_EQ(Describe(song, d), "13-15");
	}

	TEST(ClipDrag, NeighborsDontOverlapInOtherTempo) {
		DragSong song;
		song.Apply([&](Draft& draft) {
			const ParamRef tempo = {draft.Get().master->id, (ParamKey)MixerParam::BPM, "BPM"};
			AddPoint(draft, tempo, 15.999, 120.0);
			AddPoint(draft, tempo, 16.0, 240.0);
		});
		const ClipID first = song.AddAudio(song.track, 0.0, 0.0, 1.0);
		const ClipID second = song.AddAudio(song.track, 2.0, 0.0, 1.0);
		ClipDrag drag(*song.project, {first, second}, first);
		drag.MoveTo(*song.project, song.GetLanes(), 16.0, 1.0, song.track);
		song.Apply([&](Draft& draft) { return drag.Drop(draft, false); });
		EXPECT_EQ(Describe(song, song.track), "16-18 18-22");
	}
}
