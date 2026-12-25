#include "SessionRig.h"

#include "Format/MIDIFile.h"

#include <gtest/gtest.h>

namespace daw::test {
	namespace {
		struct FileImportTest : ::testing::Test {
			SessionRig rig;

			FileImport::Result Finish() {
				rig.Settle();
				std::optional<FileImport::Result> result = rig.session.GetImport().Take();
				EXPECT_TRUE(result);
				return result.value_or(FileImport::Result());
			}
			const Clip& GetClip(ClipID id) { return *find::ClipByID(rig.Get(), id).clip; }
			const Track& GetTrackOf(ClipID id) { return *find::ClipByID(rig.Get(), id).track; }
			f64 GetEnd(ClipID id) { return clips::GetEnd(GetClip(id), MakeTempoMap(rig.Get())); }
			std::filesystem::path MakeNotes(const std::string& name) {
				const std::filesystem::path path = rig.folder / name;
				EXPECT_TRUE(WriteFileAtomic(path, WriteMIDIFile({Note{{}, 1.0, 2.0, 60, 100}}, "Lead", 120.0)));
				return path;
			}
		};
	}

	TEST_F(FileImportTest, FilesLandInSequence) {
		const TrackID track = rig.AddTrack();
		const usize step = rig.GetStep();
		rig.session.GetImport().Add({rig.MakeFile("Kick.wav", 0.5), MakeNotes("Lead.mid"), rig.MakeFile("Snare.wav", 1.0)}, track, 4.0);
		EXPECT_TRUE(rig.session.GetImport().IsBusy());
		const FileImport::Result result = Finish();
		EXPECT_TRUE(result.errors.empty());
		ASSERT_EQ(result.clips.size(), 3u);
		EXPECT_EQ(rig.GetStep(), step + 1);
		EXPECT_EQ(GetClip(result.clips[0]).name, "Kick");
		EXPECT_DOUBLE_EQ(GetClip(result.clips[0]).start, 4.0);
		EXPECT_DOUBLE_EQ(GetClip(result.clips[1]).start, 5.0);
		EXPECT_TRUE(GetClip(result.clips[1]).GetMIDI());
		EXPECT_DOUBLE_EQ(GetClip(result.clips[2]).start, GetEnd(result.clips[1]));
		EXPECT_DOUBLE_EQ(GetEnd(result.clips[2]), GetClip(result.clips[2]).start + 2.0);
		for (const ClipID clip : result.clips)
			EXPECT_EQ(GetTrackOf(clip).id, track);
	}

	TEST_F(FileImportTest, FilesWithoutLaneGetTracks) {
		const TrackID first = rig.AddTrack("First");
		rig.AddTrack("Last");
		rig.session.GetImport().Add({rig.MakeFile("Kick.wav"), rig.MakeFile("Snare.wav")}, {}, 2.0, first);
		const FileImport::Result result = Finish();
		ASSERT_EQ(result.clips.size(), 2u);
		ASSERT_EQ(rig.Get().tracks.size(), 4u);
		EXPECT_EQ(rig.Get().tracks[1]->name, "Kick");
		EXPECT_EQ(rig.Get().tracks[2]->name, "Snare");
		EXPECT_EQ(rig.Get().tracks[3]->name, "Last");
		EXPECT_DOUBLE_EQ(GetClip(result.clips[0]).start, 2.0);
		EXPECT_DOUBLE_EQ(GetClip(result.clips[1]).start, 2.0);
	}

	TEST_F(FileImportTest, GroupRejectsClips) {
		const TrackID track = rig.AddTrack();
		const TrackID group = rig.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {track}); });
		rig.session.GetImport().Add({rig.MakeFile("Kick.wav")}, group, 0.0);
		const FileImport::Result result = Finish();
		ASSERT_EQ(result.clips.size(), 1u);
		EXPECT_EQ(GetTrackOf(result.clips[0]).name, "Kick");
	}

	TEST_F(FileImportTest, ReadsFailedFileAgain) {
		const std::filesystem::path path = rig.folder / "Bounce.wav";
		ASSERT_TRUE(WriteFileAtomic(path, "not a sound yet"));
		const auto add = [&] {
			rig.session.GetImport().Add({path}, {}, 0.0);
			rig.Settle();
			return rig.session.GetImport().Take()->clips.size();
		};
		EXPECT_EQ(add(), 0u);
		rig.MakeFile("Bounce.wav");
		EXPECT_EQ(add(), 1u);
	}

	TEST_F(FileImportTest, ReportsUnreadableFiles) {
		const std::filesystem::path broken = rig.folder / "Broken.wav";
		ASSERT_TRUE(WriteFileAtomic(broken, "this is no sound"));
		rig.session.GetImport().Add({broken, rig.MakeFile("Kick.wav"), rig.folder / "Readme.txt"}, {}, 0.0);
		const FileImport::Result result = Finish();
		EXPECT_EQ(result.clips.size(), 1u);
		ASSERT_EQ(result.errors.size(), 1u);
		EXPECT_TRUE(result.errors[0].starts_with("Broken.wav: "));
		rig.session.GetImport().Add({rig.folder / "Readme.txt"}, {}, 0.0);
		EXPECT_FALSE(rig.session.GetImport().IsBusy());
	}

	TEST_F(FileImportTest, WaitsWhileDragging) {
		const TrackID track = rig.AddTrack();
		const i32 owner = 0;
		const auto drag = [&](f64 way) {
			rig.GetDocument().Drag(&owner, "Volume", [&](Draft& draft) { draft.EditTrack(track)->mixer.volumeDb += way; });
		};
		rig.session.GetImport().Add({rig.MakeFile("Kick.wav")}, track, 4.0);
		drag(-2.0);
		rig.Settle();
		EXPECT_TRUE(rig.session.GetImport().IsBusy());
		drag(-3.0);
		rig.GetDocument().EndDrag();
		EXPECT_EQ(Finish().clips.size(), 1u);
		EXPECT_EQ(find::TrackByID(rig.Get(), track)->mixer.volumeDb, -3.0);
	}

	TEST_F(FileImportTest, NewProjectDropsPendingFiles) {
		rig.session.GetImport().Add({rig.MakeFile("Kick.wav")}, {}, 0.0);
		rig.session.New();
		rig.Settle();
		EXPECT_FALSE(rig.session.GetImport().IsBusy());
		EXPECT_FALSE(rig.session.GetImport().Take());
		EXPECT_TRUE(rig.Get().tracks.empty());
	}
}
