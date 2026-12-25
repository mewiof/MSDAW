#include "Base/File.h"
#include "SessionRig.h"

namespace daw::test {
	TEST(Document, DragIsOneStep) {
		Document document;
		const TrackID track = document.Apply("Add", [](Draft& draft) { return edits::AddTrack(draft, {}, "A"); });
		const i32 owner = 0;
		for (const f64 volume : {-3.0, -6.0, -9.0})
			document.Drag(&owner, "Volume", [&](Draft& draft) { draft.EditTrack(track)->mixer.volumeDb += volume; });
		EXPECT_EQ(document.GetDragOwner(), &owner);
		EXPECT_EQ(find::TrackByID(document.Get(), track)->mixer.volumeDb, -9.0);
		document.EndDrag();
		EXPECT_EQ(document.GetDragOwner(), nullptr);
		EXPECT_EQ(document.GetHistory().GetIndex(), 2u);
		EXPECT_EQ(document.GetHistory().GetUndoLabel(), "Volume");
		document.Undo();
		EXPECT_EQ(find::TrackByID(document.Get(), track)->mixer.volumeDb, 0.0);
	}

	TEST(Document, NextEditEndsDrag) {
		Document document;
		const i32 first = 0;
		const i32 second = 0;
		const auto add = [](Draft& draft) { edits::AddTrack(draft, {}, "T"); };
		document.Drag(&first, "First", add);
		document.Drag(&second, "Second", add);
		EXPECT_EQ(document.Get().tracks.size(), 2u);
		EXPECT_EQ(document.GetHistory().GetUndoLabel(), "First");
		document.Apply("Third", add);
		EXPECT_EQ(document.GetHistory().GetIndex(), 3u);
		document.Drag(&first, "Fourth", add);
		document.Undo();
		EXPECT_EQ(document.Get().tracks.size(), 3u);
		EXPECT_EQ(document.GetHistory().GetRedoLabel(), "Fourth");
		document.Drag(&first, "Fifth", add);
		document.CancelDrag();
		EXPECT_EQ(document.Get().tracks.size(), 3u);
		EXPECT_EQ(document.GetDragOwner(), nullptr);
	}

	TEST(Document, AmendAddsNoStep) {
		Document document;
		const TrackID track = document.Apply("Add", [](Draft& draft) { return edits::AddTrack(draft, {}, "A"); });
		document.Apply("Rename", [&](Draft& draft) { draft.EditTrack(track)->name = "B"; });
		document.Rewrite([&](Draft& draft) {
			if (Track* edited = draft.EditTrack(track))
				edited->mixer.pan = 0.5;
		});
		EXPECT_EQ(document.GetHistory().GetIndex(), 2u);
		EXPECT_EQ(find::TrackByID(document.Get(), track)->mixer.pan, 0.5);
		document.Undo();
		EXPECT_EQ(find::TrackByID(document.Get(), track)->name, "A");
		EXPECT_EQ(find::TrackByID(document.Get(), track)->mixer.pan, 0.5);
	}

	TEST(Document, TracksFilePath) {
		const std::filesystem::path path = std::filesystem::temp_directory_path() / TextPath("MSDAW Prüfung.msdaw");
		std::vector<std::string> warnings;
		Document document;
		EXPECT_EQ(document.GetName(), "Untitled");
		EXPECT_FALSE(document.IsModified());
		document.Apply("Add", [](Draft& draft) { return edits::AddTrack(draft, {}, "A"); });
		document.view.loopEnd = 12.0;
		EXPECT_TRUE(document.IsModified());
		ASSERT_TRUE(document.Save(path));
		EXPECT_FALSE(document.IsModified());
		EXPECT_EQ(document.GetPath(), path);
		EXPECT_EQ(document.GetName(), "MSDAW Prüfung");

		const u32 serial = document.GetSerial();
		document.New();
		EXPECT_NE(document.GetSerial(), serial);
		EXPECT_TRUE(document.GetPath().empty());
		EXPECT_TRUE(document.Get().tracks.empty());
		document.Apply("Add", [](Draft& draft) { return edits::AddTrack(draft, {}, "Mine"); });
		EXPECT_FALSE(document.Open(path.parent_path() / "MSDAWNothing.msdaw", warnings));
		EXPECT_EQ(document.Get().tracks[0]->name, "Mine");
		EXPECT_TRUE(document.IsModified());

		ASSERT_TRUE(document.Open(path, warnings));
		EXPECT_TRUE(warnings.empty());
		EXPECT_EQ(document.Get().tracks[0]->name, "A");
		EXPECT_EQ(document.view.loopEnd, 12.0);
		EXPECT_EQ(document.GetPath(), path);
		EXPECT_FALSE(document.IsModified());
		EXPECT_FALSE(document.GetHistory().CanUndo());

		ProjectFile file;
		ASSERT_TRUE(LoadProject(path, file));
		document.Restore(std::move(file), path, "Back");
		EXPECT_TRUE(document.IsModified());
		EXPECT_EQ(document.GetName(), "Back");
		EXPECT_EQ(document.GetPath(), path);
		std::filesystem::remove(path);
	}

	TEST(Document, RelativePathsFindSamples) {
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / "MSDAWRelative";
		std::filesystem::create_directories(folder / "Samples");
		ASSERT_TRUE(WriteFileAtomic(folder / "Samples" / "Kick.wav", "x"));
		const std::filesystem::path before = std::filesystem::current_path();
		std::filesystem::current_path(folder);
		Document document;
		document.Apply("Add", [&](Draft& draft) {
			AudioClip audio;
			audio.path = PathText(folder / "Samples" / "Kick.wav");
			edits::AddAudioClip(draft, edits::AddTrack(draft), 0.0, audio, "Kick");
		});
		const Status saved = document.Save("Samples/../Song.msdaw");
		std::string text;
		(void)ReadFile(folder / "Song.msdaw", text);
		std::vector<std::string> warnings;
		const Status opened = document.Open("Song.msdaw", warnings);
		std::filesystem::current_path(before);
		std::filesystem::remove_all(folder);
		EXPECT_TRUE(saved);
		EXPECT_TRUE(opened);
		EXPECT_NE(text.find("\"relative\": \"Samples/Kick.wav\""), std::string::npos);
		EXPECT_EQ(document.GetPath().native(), (folder / "Song.msdaw").native());
	}

	TEST(Document, LegacyProjectNeedsNewName) {
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "MSDAWOld.msdaw";
		ASSERT_TRUE(WriteFileAtomic(path, "PROJECT_BEGIN\r\nVERSION 7\r\nBPM 150\r\nPROJECT_END\r\n"));
		Document document;
		std::vector<std::string> warnings;
		const Status status = document.Open(path, warnings);
		std::filesystem::remove(path);
		ASSERT_TRUE(status) << status.message;
		EXPECT_EQ(document.GetName(), "MSDAWOld");
		EXPECT_TRUE(document.GetPath().empty());
	}
}
