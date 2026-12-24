#include "Build.h"
#include "Edit/History.h"

#include <gtest/gtest.h>

namespace daw::test {
	static Ref<Project> WithTempo(const Ref<Project>& project, f64 bpm) {
		Draft draft(project);
		draft.EditProject().bpm = bpm;
		return draft.Finish();
	}

	TEST(Draft, EditClonesOnlyPathToNode) {
		Song song;
		const TrackID a = song.AddTrack("A");
		const TrackID b = song.AddTrack("B");
		song.AddMIDI(a, 0.0, 4.0);
		const TrackID group = song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {a}); });
		const Ref<Project> before = song.project;

		song.Apply([&](Draft& draft) { draft.EditTrack(a)->name = "A2"; });

		EXPECT_EQ(find::TrackByID(*before, a)->name, "A");
		EXPECT_EQ(song.GetTrack(a).name, "A2");
		EXPECT_NE(before->tracks[0], song.project->tracks[0]);
		EXPECT_EQ(before->tracks[0]->id, group);
		EXPECT_EQ(before->tracks[1], song.project->tracks[1]);
		EXPECT_EQ(find::TrackByID(*before, a)->clips[0], song.GetTrack(a).clips[0]);
		EXPECT_EQ(before->tracks[1]->id, b);
	}

	TEST(Draft, ReachesNestedDevices) {
		Song song;
		const TrackID track = song.AddTrack();
		const DeviceID outer = song.AddDevice(track, "Rack");
		const ChainID chain = song.GetDevice(outer).GetRack()->chains[0]->id;
		const DeviceID inner = song.AddDevice(chain, "Rack");
		const ChainID deep = song.GetDevice(inner).GetRack()->chains[0]->id;
		const DeviceID limiter = song.AddDevice(deep, "Limiter");
		const Ref<Project> before = song.project;

		song.Apply([&](Draft& draft) { draft.EditDevice(limiter)->enabled = false; });

		EXPECT_TRUE(find::DeviceByID(*before, limiter).device->enabled);
		const DevicePlace place = find::DeviceByID(*song.project, limiter);
		ASSERT_TRUE(place);
		EXPECT_FALSE(place.device->enabled);
		ASSERT_EQ(place.racks.size(), 2u);
		EXPECT_EQ(place.racks[0]->id, outer);
		EXPECT_EQ(place.racks[1]->id, inner);
		EXPECT_EQ(place.chain->id, deep);
		EXPECT_EQ(find::TrackOfOwner(*song.project, limiter)->id, track);
	}

	TEST(Draft, UnknownIDsChangeNothing) {
		Song song;
		const Ref<Project> before = song.project;
		song.Apply([&](Draft& draft) {
			EXPECT_EQ(draft.EditTrack({999999999}), nullptr);
			EXPECT_EQ(draft.EditClip({999999999}), nullptr);
			EXPECT_EQ(draft.EditDevice({999999999}), nullptr);
			EXPECT_EQ(draft.EditChain({999999999}), nullptr);
		});
		EXPECT_EQ(song.project, before);
	}

	TEST(History, UndoAndRedoRestoreVersions) {
		const Ref<Project> open = MakeProject();
		History history(open);
		EXPECT_FALSE(history.CanUndo());
		const Ref<Project> fast = WithTempo(open, 140.0);
		history.Commit("Tempo", fast);
		EXPECT_EQ(history.GetUndoLabel(), "Tempo");
		history.Undo();
		EXPECT_EQ(history.GetCurrent(), open);
		EXPECT_EQ(history.GetRedoLabel(), "Tempo");
		history.Redo();
		EXPECT_EQ(history.GetCurrent(), fast);
		history.Undo();
		history.Commit("Other", WithTempo(open, 90.0));
		EXPECT_FALSE(history.CanRedo());
	}

	TEST(History, GestureIsOneStep) {
		History history(MakeProject());
		for (const f64 bpm : {121.0, 122.0, 123.0})
			history.UpdateGesture(WithTempo(history.GetGestureBase(), bpm));
		EXPECT_EQ(history.GetCurrent()->bpm, 123.0);
		EXPECT_FALSE(history.CanUndo());
		history.EndGesture("Tempo");
		EXPECT_EQ(history.GetStepCount(), 2u);
		history.Undo();
		EXPECT_EQ(history.GetCurrent()->bpm, 120.0);

		history.UpdateGesture(WithTempo(history.GetGestureBase(), 99.0));
		history.CancelGesture();
		EXPECT_EQ(history.GetCurrent()->bpm, 120.0);
		history.UpdateGesture(history.GetGestureBase());
		history.EndGesture("Nothing");
		EXPECT_EQ(history.GetIndex(), 0u);
	}

	TEST(History, MergeKeyJoinsSteps) {
		History history(MakeProject());
		for (const f64 bpm : {121.0, 122.0, 123.0})
			history.Commit("Tempo", WithTempo(history.GetCurrent(), bpm), "tempo");
		EXPECT_EQ(history.GetStepCount(), 2u);
		history.BreakMerge();
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 124.0), "tempo");
		EXPECT_EQ(history.GetStepCount(), 3u);
		history.Undo();
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 125.0), "tempo");
		EXPECT_EQ(history.GetStepCount(), 3u);
	}

	TEST(History, LimitsSteps) {
		History history(MakeProject());
		for (u32 i = 0; i < 300; ++i)
			history.Commit("Tempo", WithTempo(history.GetCurrent(), 30.0 + i));
		EXPECT_EQ(history.GetStepCount(), History::kDepth + 1);
		history.JumpTo(0);
		EXPECT_EQ(history.GetCurrent()->bpm, 30.0 + 99);
	}

	TEST(History, TracksSavedVersion) {
		History history(MakeProject());
		EXPECT_FALSE(history.IsModified());
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 140.0));
		EXPECT_TRUE(history.IsModified());
		history.MarkSaved();
		history.Undo();
		EXPECT_TRUE(history.IsModified());
		history.Redo();
		EXPECT_FALSE(history.IsModified());
		history.Amend(WithTempo(history.GetCurrent(), 140.5));
		EXPECT_FALSE(history.IsModified());
		history.Touch();
		EXPECT_TRUE(history.IsModified());
	}

	TEST(History, ClearKeepsCurrentVersion) {
		History history(MakeProject());
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 140.0));
		history.Clear();
		EXPECT_FALSE(history.CanUndo());
		EXPECT_EQ(history.GetCurrent()->bpm, 140.0);
		EXPECT_TRUE(history.IsModified());
	}
}
