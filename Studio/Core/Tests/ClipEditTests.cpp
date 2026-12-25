#include "Build.h"
#include "Edit/CurveEdits.h"

#include <gtest/gtest.h>

namespace daw::test {
	using namespace edits;

	struct Lanes : Song {
		TrackID a = AddTrack("A");
		TrackID b = AddTrack("B");
	};

	TEST(ClipEdits, DroppedClipCoversTrimsAndSplits) {
		Lanes song;
		song.AddMIDI(song.a, 0.0, 4.0);
		song.AddMIDI(song.a, 4.0, 2.0);
		const ClipID last = song.AddMIDI(song.a, 6.0, 6.0);
		song.AddMIDI(song.a, 3.0, 4.0);
		EXPECT_EQ(Describe(song, song.a), "0-3 3-7 7-12");
		EXPECT_EQ(song.GetClip(last).GetMIDI()->offset, 1.0);
		song.AddMIDI(song.a, 8.0, 1.0);
		EXPECT_EQ(Describe(song, song.a), "0-3 3-7 7-8 8-9 9-12");
		EXPECT_EQ(song.GetClip(last).start, 7.0);
	}

	TEST(ClipEdits, RemovesTinyRests) {
		Lanes song;
		song.AddMIDI(song.a, 0.0, 4.0);
		song.AddMIDI(song.a, clips::kMinLength * 0.5, 2.0);
		EXPECT_EQ(song.GetTrack(song.a).clips.size(), 2u);
		EXPECT_EQ(song.GetTrack(song.a).clips[0]->start, clips::kMinLength * 0.5);
	}

	TEST(ClipEdits, TouchingClipsDontOverlap) {
		Lanes song;
		const ClipID audio = song.AddAudio(song.a, 0.1, 0.0, 1.0 / 3.0);
		const Ref<Clip> before = song.project->tracks[0]->clips[0];
		song.AddMIDI(song.a, song.GetEnd(audio), 1.0);
		EXPECT_EQ(song.project->tracks[0]->clips[0], before);
	}

	TEST(ClipEdits, CropKeepsContentPosition) {
		Lanes song;
		const ClipID midi = song.AddMIDI(song.a, 4.0, 4.0, {MakeNote(1.0)});
		song.Apply([&](Draft& draft) { ResizeClipLeft(draft, midi, 6.0, 0.25); });
		EXPECT_EQ(Describe(song, song.a), "6-8");
		EXPECT_EQ(song.GetClip(midi).GetMIDI()->offset, 2.0);
		song.Apply([&](Draft& draft) { ResizeClipLeft(draft, midi, 0.0, 0.25); });
		EXPECT_EQ(Describe(song, song.a), "4-8");
		song.Apply([&](Draft& draft) { ResizeClipRight(draft, midi, 3.0, 0.25); });
		EXPECT_EQ(Describe(song, song.a), "4-4.25");
	}

	TEST(ClipEdits, AudioEdgesStopAtFileEnds) {
		Lanes song;
		const ClipID clip = song.AddAudio(song.a, 4.0, 1.0, 2.0, 5.0);
		EXPECT_EQ(Describe(song, song.a), "4-8");
		song.Apply([&](Draft& draft) { ResizeClipLeft(draft, clip, 0.0, 0.25); });
		EXPECT_EQ(Describe(song, song.a), "2-8");
		EXPECT_NEAR(song.GetClip(clip).GetAudio()->offset, 0.0, 1e-9);
		song.Apply([&](Draft& draft) { ResizeClipRight(draft, clip, 100.0, 0.25); });
		EXPECT_EQ(Describe(song, song.a), "2-12");
		EXPECT_NEAR(song.GetClip(clip).GetAudio()->length, 5.0, 1e-9);
	}

	TEST(ClipEdits, CropFollowsTempoRamp) {
		Lanes song;
		song.Apply([&](Draft& draft) {
			const ParamRef tempo = {draft.Get().master->id, (ParamKey)MixerParam::BPM, "BPM"};
			AddPoint(draft, tempo, 0.0, 60.0);
			AddPoint(draft, tempo, 16.0, 180.0);
		});
		const ClipID clip = song.AddAudio(song.a, 2.0, 0.0, 4.0, 4.0);
		const f64 end = song.GetEnd(clip);
		song.Apply([&](Draft& draft) { ResizeClipLeft(draft, clip, 4.0, 0.25); });
		EXPECT_NEAR(song.GetEnd(clip), end, 1e-9);
		const AudioClip& audio = *song.GetClip(clip).GetAudio();
		EXPECT_NEAR(audio.offset + audio.length, 4.0, 1e-9);
		song.Apply([&](Draft& draft) { ResizeClipLeft(draft, clip, 0.0, 0.25); });
		EXPECT_NEAR(song.GetClip(clip).start, 2.0, 1e-9);
	}

	TEST(ClipEdits, SplitHalvesPlaySeamlessly) {
		Lanes song;
		const ClipID midi = song.AddMIDI(song.a, 0.0, 8.0);
		const ClipID audio = song.AddAudio(song.b, 0.0, 1.0, 4.0, 10.0);
		song.Apply([&](Draft& draft) {
			EditAudioClips(draft, {audio}, [](AudioClip& edited, const Clip&) { edited.fadeIn = edited.fadeOut = 1.0; });
		});
		const ClipIDs halves = song.Apply([&](Draft& draft) { return SplitClips(draft, {midi, audio}, 3.0); });
		ASSERT_EQ(halves.size(), 2u);
		EXPECT_EQ(Describe(song, song.a), "0-3 3-8");
		EXPECT_EQ(Describe(song, song.b), "0-3 3-8");
		EXPECT_EQ(song.GetClip(halves[0]).GetMIDI()->sequence, song.GetClip(midi).GetMIDI()->sequence);
		const AudioClip& left = *song.GetClip(audio).GetAudio();
		const AudioClip& right = *song.GetClip(halves[1]).GetAudio();
		EXPECT_NEAR(left.offset + left.length, right.offset, 1e-9);
		EXPECT_EQ(left.fadeIn, 1.0);
		EXPECT_EQ(left.fadeOut, 0.0);
		EXPECT_EQ(right.fadeIn, 0.0);
		EXPECT_EQ(right.fadeOut, 1.0);
		EXPECT_TRUE(song.Apply([&](Draft& draft) { return SplitClips(draft, {midi}, 3.0); }).empty());
	}

	TEST(ClipEdits, BlockMovesWithoutCuttingItself) {
		Lanes song;
		const ClipID first = song.AddMIDI(song.a, 0.0, 4.0);
		const ClipID second = song.AddMIDI(song.a, 4.0, 4.0);
		song.AddMIDI(song.a, 8.0, 4.0);
		song.Apply([&](Draft& draft) { MoveClips(draft, {{first, song.a, 2.0}, {second, song.a, 6.0}}); });
		EXPECT_EQ(Describe(song, song.a), "2-6 6-10 10-12");
		song.Apply([&](Draft& draft) { MoveClips(draft, {{second, song.b, 1.0}}); });
		EXPECT_EQ(Describe(song, song.a), "2-6 10-12");
		EXPECT_EQ(Describe(song, song.b), "1-5");
	}

	TEST(ClipEdits, ClipsCantLandOnGroupsOrMaster) {
		Lanes song;
		const ClipID clip = song.AddMIDI(song.a, 0.0, 4.0);
		const TrackID group = song.Apply([&](Draft& draft) { return GroupTracks(draft, {song.b}); });
		song.Apply([&](Draft& draft) { MoveClips(draft, {{clip, group, 0.0}, {clip, draft.Get().master->id, 0.0}}); });
		EXPECT_EQ(Describe(song, song.a), "0-4");
		EXPECT_FALSE(song.Apply([&](Draft& draft) { return AddMIDIClip(draft, group, 0.0, 4.0, ""); }));
	}

	TEST(ClipEdits, DuplicatesFollowBlockAndShareNotes) {
		Lanes song;
		const ClipID a = song.AddMIDI(song.a, 1.0, 2.0);
		const ClipID b = song.AddMIDI(song.b, 2.0, 3.0);
		const ClipIDs copies = song.Apply([&](Draft& draft) { return DuplicateClips(draft, {a, b}); });
		EXPECT_EQ(Describe(song, song.a), "1-3 5-7");
		EXPECT_EQ(Describe(song, song.b), "2-5 6-9");
		EXPECT_EQ(find::CountSequenceUsers(*song.project, song.GetClip(a).GetMIDI()->sequence), 2u);
		song.Apply([&](Draft& draft) { MakeClipsUnique(draft, {copies[0]}); });
		EXPECT_EQ(find::CountSequenceUsers(*song.project, song.GetClip(a).GetMIDI()->sequence), 1u);
	}

	TEST(ClipEdits, ClipboardKeepsBlockShape) {
		Lanes song;
		const TrackID c = song.AddTrack("C");
		const ClipID a = song.AddMIDI(song.a, 4.0, 2.0, {MakeNote(0.5)});
		const ClipID linked = song.Apply([&](Draft& draft) { return DuplicateClips(draft, {a}); })[0];
		const ClipID b = song.AddAudio(song.b, 5.0, 0.0, 1.0);
		const ClipClipboard clipboard = CopyClips(*song.project, {b, a, linked});
		const SequenceID original = song.GetClip(a).GetMIDI()->sequence;
		song.Apply([&](Draft& draft) { draft.EditSequence(original)->notes.clear(); });

		const ClipIDs pasted = song.Apply([&](Draft& draft) { return PasteClips(draft, clipboard, song.b, 20.0); });
		ASSERT_EQ(pasted.size(), 3u);
		EXPECT_EQ(Describe(song, song.b), "5-7 20-22 22-24");
		EXPECT_EQ(Describe(song, c), "21-23");
		const SequenceID pastedNotes = song.GetTrack(song.b).clips[1]->GetMIDI()->sequence;
		EXPECT_NE(pastedNotes, original);
		EXPECT_EQ(song.GetTrack(song.b).clips[2]->GetMIDI()->sequence, pastedNotes);
		EXPECT_EQ(find::SequenceByID(*song.project, pastedNotes)->notes.size(), 1u);

		EXPECT_EQ(song.Apply([&](Draft& draft) { return PasteClips(draft, clipboard, c, 40.0); }).size(), 2u);
	}

	TEST(ClipEdits, ReverseMirrorsWindow) {
		Lanes song;
		const ClipID clip = song.AddAudio(song.a, 0.0, 1.0, 2.0, 10.0);
		song.Apply([&](Draft& draft) { ReverseClips(draft, {clip}); });
		EXPECT_TRUE(song.GetClip(clip).GetAudio()->reversed);
		EXPECT_NEAR(song.GetClip(clip).GetAudio()->offset, 7.0, 1e-12);
		EXPECT_EQ(Describe(song, song.a), "0-4");
		song.Apply([&](Draft& draft) { ReverseClips(draft, {clip}); });
		EXPECT_NEAR(song.GetClip(clip).GetAudio()->offset, 1.0, 1e-12);
	}

	TEST(ClipEdits, WarpTogglesWithoutJump) {
		Lanes song;
		const ClipID clip = song.AddAudio(song.a, 0.0, 0.0, 2.0);
		song.Apply([&](Draft& draft) { SetWarpEnabled(draft, {clip}, true); });
		EXPECT_EQ(Describe(song, song.a), "0-4");
		song.Apply([&](Draft& draft) { draft.EditProject().bpm = 60.0; });
		EXPECT_EQ(Describe(song, song.a), "0-4");
		song.Apply([&](Draft& draft) { SetWarpEnabled(draft, {clip}, false); });
		EXPECT_EQ(Describe(song, song.a), "0-2");
	}

	TEST(ClipEdits, LongerClipCutsNeighbor) {
		Lanes song;
		const ClipID clip = song.AddAudio(song.a, 0.0, 0.0, 2.0);
		song.AddMIDI(song.a, 4.0, 8.0);
		song.Apply([&](Draft& draft) {
			EditAudioClips(draft, {clip}, [](AudioClip& audio, const Clip&) { audio.semitones = -12.0; });
		});
		EXPECT_EQ(Describe(song, song.a), "0-8 8-12");
		song.Apply([&](Draft& draft) {
			EditAudioClips(draft, {clip}, [](AudioClip& audio, const Clip&) { audio.semitones = 900.0; });
		});
		EXPECT_EQ(song.GetClip(clip).GetAudio()->semitones, 48.0);
	}

	TEST(ClipEdits, EditedNeighborsDontOverlap) {
		Lanes song;
		const ClipID first = song.AddAudio(song.a, 0.0, 0.0, 1.0);
		const ClipID second = song.AddAudio(song.a, 2.0, 1.0, 1.0);
		song.AddMIDI(song.a, 5.0, 3.0);
		song.Apply([&](Draft& draft) {
			EditAudioClips(draft, {second, first}, [](AudioClip& audio, const Clip&) { audio.semitones = -12.0; });
		});
		EXPECT_EQ(Describe(song, song.a), "0-2 2-6 6-8");
	}

	TEST(ClipEdits, CutClipDoesntRepeatFades) {
		Lanes song;
		const ClipID clip = song.AddAudio(song.a, 0.0, 0.0, 8.0);
		song.Apply([&](Draft& draft) {
			EditAudioClips(draft, {clip}, [](AudioClip& audio, const Clip&) {
				audio.fadeIn = 2.0;
				audio.fadeOut = 3.0;
			});
		});
		song.AddMIDI(song.a, 6.0, 7.5);
		ASSERT_EQ(Describe(song, song.a), "0-6 6-13.5 13.5-16");
		const AudioClip& left = *song.GetTrack(song.a).clips[0]->GetAudio();
		const AudioClip& right = *song.GetTrack(song.a).clips[2]->GetAudio();
		EXPECT_EQ(left.fadeIn, 2.0);
		EXPECT_EQ(left.fadeOut, 0.0);
		EXPECT_EQ(right.fadeIn, 0.0);
		EXPECT_NEAR(right.fadeOut, 2.5, 1e-9);
	}

	TEST(ClipEdits, PasteGoesOnBelowGroupRow) {
		Lanes song;
		const TrackID c = song.AddTrack("C");
		const ClipID first = song.AddMIDI(song.b, 0.0, 4.0);
		const ClipID second = song.AddMIDI(c, 1.0, 4.0);
		song.Apply([&](Draft& draft) { return GroupTracks(draft, {song.b, c}); });
		const ClipClipboard clipboard = CopyClips(*song.project, {second, first});
		EXPECT_EQ(song.Apply([&](Draft& draft) { return PasteClips(draft, clipboard, song.a, 8.0); }).size(), 2u);
		EXPECT_EQ(Describe(song, song.a), "8-12");
		EXPECT_EQ(Describe(song, song.b), "0-4 9-13");
		EXPECT_EQ(Describe(song, c), "1-5");
	}

	TEST(ClipEdits, FileLengthsFollowFiles) {
		Lanes song;
		const ClipID clip = song.AddAudio(song.a, 0.0, 1.0, 1.0, 0.0);
		song.AddMIDI(song.b, 0.0, 4.0);
		const Ref<Project> before = song.project;
		song.Apply([&](Draft& draft) { SetFileLengths(draft, {{"C:/other.wav", 3.0}, {"C:/test.wav", 0.0}}); });
		EXPECT_EQ(song.project, before);
		song.Apply([&](Draft& draft) { SetFileLengths(draft, {{"C:/test.wav", 4.0}}); });
		EXPECT_EQ(song.GetClip(clip).GetAudio()->fileLength, 4.0);
		song.Apply([&](Draft& draft) { ReverseClips(draft, {clip}); });
		EXPECT_EQ(song.GetClip(clip).GetAudio()->offset, 2.0);
	}

	TEST(ClipEdits, ClipLongerThanFileCropsEvenly) {
		Lanes song;
		const ClipID clip = song.AddAudio(song.a, 0.0, 0.0, 4.0, 2.0);
		song.Apply([&](Draft& draft) { ResizeClipRight(draft, clip, 7.0, clips::kMinLength); });
		EXPECT_EQ(Describe(song, song.a), "0-7");
		song.Apply([&](Draft& draft) { ResizeClipRight(draft, clip, 9.0, clips::kMinLength); });
		EXPECT_EQ(Describe(song, song.a), "0-7");
	}

	TEST(ClipEdits, ContentEndsWithLastClip) {
		Lanes song;
		EXPECT_EQ(GetContentEnd(*song.project), 0.0);
		song.AddMIDI(song.a, 4.0, 4.0);
		song.AddMIDI(song.b, 0.0, 5.0);
		EXPECT_EQ(GetContentEnd(*song.project), 8.0);
	}
}
