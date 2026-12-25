#include "Build.h"
#include "Edit/Compare.h"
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

	TEST(History, EditWithoutChangeIsNoStep) {
		History history(MakeProject());
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 140.0));
		history.Undo();
		const Ref<Project> before = history.GetCurrent();
		history.Commit("Same", WithTempo(before, 120.0));
		EXPECT_EQ(history.GetCurrent(), before);
		EXPECT_TRUE(history.CanRedo());
		history.UpdateGesture(WithTempo(before, 99.0));
		history.UpdateGesture(WithTempo(before, 120.0));
		history.EndGesture("Drag");
		EXPECT_EQ(history.GetCurrent(), before);
		EXPECT_FALSE(history.IsModified());

		history.Commit("Tempo", WithTempo(before, 121.0), "tempo");
		history.Commit("Tempo", WithTempo(before, 120.0), "tempo");
		EXPECT_EQ(history.GetCurrent(), before);
		EXPECT_EQ(history.GetStepCount(), 1u);
		history.Commit("Tempo", WithTempo(before, 122.0), "tempo");
		EXPECT_EQ(history.GetStepCount(), 2u);
	}

	TEST(History, SavedGestureStaysSaved) {
		History history(MakeProject());
		const Ref<Project> before = history.GetCurrent();
		history.UpdateGesture(WithTempo(before, 99.0));
		history.MarkSaved();
		EXPECT_FALSE(history.IsModified());
		history.Rewrite([](const Ref<Project>& project) {
			Draft draft(project);
			draft.EditProject().signature.numerator = 3;
			return draft.Finish();
		});
		EXPECT_FALSE(history.IsModified());
		history.UpdateGesture(WithTempo(history.GetGestureBase(), 98.0));
		EXPECT_TRUE(history.IsModified());
		history.MarkSaved();
		history.EndGesture("Tempo");
		EXPECT_FALSE(history.IsModified());
		EXPECT_EQ(history.GetGestureBase()->bpm, 98.0);

		history.UpdateGesture(WithTempo(history.GetGestureBase(), 98.0));
		history.MarkSaved();
		history.EndGesture("Nothing");
		EXPECT_EQ(history.GetStepCount(), 2u);
		EXPECT_FALSE(history.IsModified());
	}

	TEST(History, ComparesContents) {
		Song song;
		const TrackID track = song.AddTrack("A");
		const ClipID notes = song.AddMIDI(track, 0.0, 4.0, {MakeNote(0.0)});
		const ClipID audio = song.AddAudio(track, 4.0, 0.0, 1.0);
		const SequenceID sequence = song.GetClip(notes).GetMIDI()->sequence;
		const DeviceID rack = song.AddDevice(track, "Rack");
		const ChainID chain = song.GetDevice(rack).GetRack()->chains[0]->id;
		const DeviceID limiter = song.AddDevice(chain, "Limiter");
		const DeviceID modulator = song.AddDevice(track, "Modulator");
		const DeviceID duck = song.AddDevice(track, "AutoSidechain");
		const Ref<Device> plugin = MakePluginDevice({});
		song.Apply([&](Draft& draft) {
			edits::InsertDevice(draft, chain, 0, plugin);
			edits::MapMacro(draft, rack, 0, {limiter, 0, ""}, 0.0, 1.0, 0.0);
			edits::AddTarget(draft, modulator, {limiter, 0, ""}, 0.0, 1.0);
			edits::AddPoint(draft, {limiter, 0, ""}, 1.0, 1.0);
		});
		const auto differs = [&](const std::function<void(Draft& draft)>& edit) {
			Draft draft(song.project);
			edit(draft);
			return !HasSameContents(song.project, draft.Finish());
		};
		EXPECT_FALSE(differs([&](Draft& draft) {
			draft.EditTrack(track);
			draft.EditClip(notes);
			draft.EditSequence(sequence);
			draft.EditDevice(limiter);
			draft.EditDevice(plugin->id);
			Draft::Own((*draft.EditCurves(limiter))[0]);
		}));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditSequence(sequence)->notes[0].velocity = 1; }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditClip(notes)->GetMIDI()->offset = 1.0; }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditClip(audio)->GetAudio()->warp.grainMs = 1.0f; }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditDevice(limiter)->values[1] -= 1.0; }));
		EXPECT_TRUE(differs([&](Draft& draft) { Draft::Own((*draft.EditCurves(limiter))[0]).points[0].tension = 0.5f; }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditDevice(rack)->GetRack()->mappings[0].maximum = 0.5; }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditDevice(modulator)->GetModulator()->targets[0].enabled = false; }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditDevice(duck)->GetSidechain()->source = track; }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditDevice(plugin->id)->GetPlugin()->state = std::make_shared<PluginStateCell>(); }));
		EXPECT_TRUE(differs([&](Draft& draft) { draft.EditChain(chain)->mixer.mute = true; }));
		EXPECT_TRUE(differs([&](Draft& draft) { edits::DeleteClips(draft, {audio}); }));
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

	TEST(History, TracksVersionBeingSaved) {
		History history(MakeProject());
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 140.0));
		history.BeginSave();
		EXPECT_TRUE(history.IsModified());
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 141.0));
		history.EndSave(true);
		EXPECT_TRUE(history.IsModified());
		history.Undo();
		EXPECT_FALSE(history.IsModified());

		history.BeginSave();
		history.Amend(WithTempo(history.GetCurrent(), 142.0));
		history.EndSave(true);
		EXPECT_FALSE(history.IsModified());

		history.BeginSave();
		history.Touch();
		history.EndSave(true);
		EXPECT_TRUE(history.IsModified());
		history.BeginSave();
		history.EndSave(false);
		EXPECT_TRUE(history.IsModified());
		history.MarkSaved();
		EXPECT_FALSE(history.IsModified());

		history.Commit("Tempo", WithTempo(history.GetCurrent(), 150.0));
		history.BeginSave();
		history.Commit("Tempo", WithTempo(history.GetCurrent(), 151.0));
		history.BeginSave();
		history.EndSave(true);
		EXPECT_TRUE(history.IsModified());
		history.EndSave(false);
		EXPECT_TRUE(history.IsModified());
		EXPECT_FALSE(history.IsSaving());
		history.Undo();
		EXPECT_FALSE(history.IsModified());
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
