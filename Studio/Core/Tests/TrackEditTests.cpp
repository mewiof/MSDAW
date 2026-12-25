#include "Build.h"
#include "Devices/DeviceParams.h"

#include <gtest/gtest.h>

namespace daw::test {
	using namespace edits;

	struct Tree : Song {
		TrackID a = AddTrack("A");
		TrackID b = AddTrack("B");
		TrackID c = AddTrack("C");
		TrackID d = AddTrack("D");

		std::string Text() const { return Describe(project->tracks); }
	};

	TEST(TrackEdits, NewTracksGetNamesAndColors) {
		Song song;
		const TrackID first = song.AddTrack();
		const TrackID second = song.AddTrack();
		song.Apply([&](Draft& draft) { AddTrack(draft, first, "Between"); });
		EXPECT_EQ(Describe(song.project->tracks), "Track 1 Between Track 2");
		EXPECT_NE(song.GetTrack(first).color, song.GetTrack(second).color);
	}

	TEST(TrackEdits, AddAfterGroupSkipsChildren) {
		Tree tree;
		const TrackID group = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.b, tree.c}); });
		tree.Apply([&](Draft& draft) { AddTrack(draft, group, "New"); });
		EXPECT_EQ(tree.Text(), "A Group(B C) New D");
		tree.Apply([&](Draft& draft) { AddTrack(draft, tree.b, "In"); });
		EXPECT_EQ(tree.Text(), "A Group(B In C) New D");
	}

	TEST(TrackEdits, GroupMovesWithChildren) {
		Tree tree;
		const TrackID group = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.a, tree.b}); });
		tree.AddMIDI(tree.a, 0.0, 4.0);
		EXPECT_TRUE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {group}, tree.d, DropSide::After); }));
		EXPECT_EQ(tree.Text(), "C D Group(A B)");
		EXPECT_EQ(tree.GetTrack(tree.a).clips.size(), 1u);
		tree.Apply([&](Draft& draft) { RemoveTracks(draft, {group}); });
		EXPECT_EQ(tree.Text(), "C D");
	}

	TEST(TrackEdits, MovesKeepOrder) {
		Tree tree;
		const TrackID group = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.c}); });
		EXPECT_TRUE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {tree.d, tree.a}, group, DropSide::Inside); }));
		EXPECT_EQ(tree.Text(), "B Group(C A D)");
		EXPECT_TRUE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {tree.a, tree.c, tree.d}, tree.b, DropSide::Before); }));
		EXPECT_EQ(tree.Text(), "C A D B");
	}

	TEST(TrackEdits, OnlyEmptiedGroupsGo) {
		Tree tree;
		const TrackID empty = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.a}); });
		const TrackID outer = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.b}); });
		const TrackID inner = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.b}); });
		tree.Apply([&](Draft& draft) { RemoveTracks(draft, {tree.a}); });
		const DeviceID modulator = tree.AddDevice(tree.c, "Modulator");
		tree.Apply([&](Draft& draft) {
			AddTarget(draft, modulator, {outer, (ParamKey)MixerParam::Volume, ""}, -10.0, 0.0);
			AddTarget(draft, modulator, {empty, (ParamKey)MixerParam::Volume, ""}, -10.0, 0.0);
		});
		EXPECT_EQ(tree.Text(), "Group() Group(Group(B)) C D");
		EXPECT_TRUE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {tree.d}, tree.c, DropSide::Before); }));
		EXPECT_EQ(tree.Text(), "Group() Group(Group(B)) D C");
		EXPECT_TRUE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {tree.b}, tree.d, DropSide::After); }));
		EXPECT_EQ(tree.Text(), "Group() D B C");
		EXPECT_EQ(find::TrackByID(*tree.project, inner), nullptr);
		ASSERT_EQ(tree.GetDevice(modulator).GetModulator()->targets.size(), 1u);
		EXPECT_EQ(tree.GetDevice(modulator).GetModulator()->targets[0].param.owner.value, empty.value);
	}

	TEST(TrackEdits, GroupCantMoveIntoItself) {
		Tree tree;
		const TrackID inner = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.a}); });
		const TrackID outer = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {inner, tree.b}); });
		const Ref<Project> before = tree.project;
		EXPECT_FALSE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {outer}, inner, DropSide::Inside); }));
		EXPECT_FALSE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {outer}, tree.a, DropSide::Before); }));
		EXPECT_FALSE(tree.Apply([&](Draft& draft) { return MoveTracks(draft, {tree.c}, tree.d, DropSide::Inside); }));
		EXPECT_EQ(tree.project, before);
	}

	TEST(TrackEdits, GroupAndUngroup) {
		Tree tree;
		const TrackID inner = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.b, tree.c}); });
		const TrackID outer = tree.Apply([&](Draft& draft) { return GroupTracks(draft, {tree.b, inner, tree.a}); });
		EXPECT_EQ(tree.Text(), "Group(A Group(B C)) D");
		tree.Apply([&](Draft& draft) { UngroupTrack(draft, outer); });
		EXPECT_EQ(tree.Text(), "A Group(B C) D");
		EXPECT_EQ(find::ParentOf(*tree.project, tree.b)->id, inner);
		EXPECT_EQ(find::ParentOf(*tree.project, tree.a), nullptr);
	}

	TEST(TrackEdits, SoloIsExclusive) {
		Tree tree;
		tree.Apply([&](Draft& draft) { SetSolo(draft, {tree.a}, true, true); });
		tree.Apply([&](Draft& draft) { SetSolo(draft, {tree.b}, true, false); });
		EXPECT_TRUE(tree.GetTrack(tree.a).mixer.solo && tree.GetTrack(tree.b).mixer.solo);
		tree.Apply([&](Draft& draft) { SetSolo(draft, {tree.c}, true, true); });
		EXPECT_FALSE(tree.GetTrack(tree.a).mixer.solo || tree.GetTrack(tree.b).mixer.solo);
		EXPECT_TRUE(tree.GetTrack(tree.c).mixer.solo);
	}

	TEST(TrackEdits, DuplicateIsIndependent) {
		Song song;
		const TrackID track = song.AddTrack("Drums");
		const TrackID other = song.AddTrack("Bass");
		song.AddMIDI(track, 0.0, 4.0, {MakeNote(0.0)});
		song.Apply([&](Draft& draft) { return DuplicateClips(draft, {song.GetTrack(track).clips[0]->id}); });
		const DeviceID rack = song.AddDevice(track, "Rack");
		const DeviceID inside = song.AddDevice(song.GetDevice(rack).GetRack()->chains[0]->id, "Limiter");
		song.Apply([&](Draft& draft) { MapMacro(draft, rack, 0, {inside, limiter::Gain, ""}, 0.0, 24.0, 0.5); });
		const DeviceID modulator = song.AddDevice(track, "Modulator");
		song.Apply([&](Draft& draft) {
			AddTarget(draft, modulator, {inside, limiter::Ceiling, ""}, -12.0, 0.0);
			AddTarget(draft, modulator, {other, (ParamKey)MixerParam::Volume, ""}, -10.0, 0.0);
		});

		const TrackIDs copies = song.Apply([&](Draft& draft) { return DuplicateTracks(draft, {track}); });
		ASSERT_EQ(copies.size(), 1u);
		const Track& copy = song.GetTrack(copies[0]);
		EXPECT_EQ(Describe(song.project->tracks), "Drums Drums Bass");
		ASSERT_EQ(copy.clips.size(), 2u);
		EXPECT_EQ(copy.clips[0]->GetMIDI()->sequence, copy.clips[1]->GetMIDI()->sequence);
		EXPECT_NE(copy.clips[0]->GetMIDI()->sequence, song.GetTrack(track).clips[0]->GetMIDI()->sequence);
		ASSERT_NE(find::SequenceByID(*song.project, copy.clips[0]->GetMIDI()->sequence), nullptr);

		const Rack& copiedRack = *copy.devices[0]->GetRack();
		EXPECT_EQ(copiedRack.mappings[0].target.owner.value, copiedRack.chains[0]->devices[0]->id.value);
		const Modulator& copiedModulator = *copy.devices[1]->GetModulator();
		EXPECT_EQ(copiedModulator.targets[0].param.owner.value, copiedRack.chains[0]->devices[0]->id.value);
		EXPECT_EQ(copiedModulator.targets[1].param.owner.value, other.value);
	}
}
