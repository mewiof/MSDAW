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

	TEST(Document, SaveKeepsDragOpen) {
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "MSDAWDrag.msdaw";
		Document document;
		const TrackID track = document.Apply("Add", [](Draft& draft) { return edits::AddTrack(draft, {}, "A"); });
		const i32 owner = 0;
		const auto drag = [&](f64 way) {
			document.Drag(&owner, "Volume", [&](Draft& draft) { draft.EditTrack(track)->mixer.volumeDb += way; });
		};
		drag(-2.0);
		ASSERT_TRUE(document.Save(path));
		EXPECT_FALSE(document.IsModified());
		EXPECT_EQ(document.GetDragOwner(), &owner);
		ProjectFile file;
		ASSERT_TRUE(LoadProject(path, file));
		EXPECT_EQ(file.project->tracks[0]->mixer.volumeDb, -2.0);
		drag(-3.0);
		EXPECT_TRUE(document.IsModified());
		document.EndDrag();
		EXPECT_EQ(document.Get().tracks[0]->mixer.volumeDb, -3.0);
		EXPECT_EQ(document.GetHistory().GetIndex(), 2u);
		std::filesystem::remove(path);
	}

	TEST(Document, CopiesStartWithSameView) {
		Document document;
		const auto apply = [&](auto&& edit) { return document.Apply("Test", edit); };
		const TrackID track = apply([](Draft& draft) { return edits::AddTrack(draft, {}, "A"); });
		const ClipID clip = apply([&](Draft& draft) { return edits::AddMIDIClip(draft, track, 0.0, 8.0, "Clip"); });
		const Ref<Device> device = MakeDevice("Limiter");
		apply([&](Draft& draft) { edits::InsertDevice(draft, track, 0, device); });
		const GridSetting grid = {1, 32, false};
		document.view.clipGrids[clip] = grid;
		document.view.devices[device->id].Set("folded", 1.0);
		document.view.tracks[track] = {true, 90.0f, true, {device->id, 0, {}}};

		const auto getGrid = [&](ClipID id) { return document.view.clipGrids.at(id); };
		EXPECT_EQ(getGrid(apply([&](Draft& draft) { return edits::SplitClips(draft, {clip}, 4.0); }).at(0)), grid);
		EXPECT_EQ(getGrid(apply([&](Draft& draft) { return edits::DuplicateClips(draft, {clip}); }).at(0)), grid);
		const edits::ClipClipboard copied = edits::CopyClips(document.Get(), {clip});
		EXPECT_EQ(getGrid(apply([&](Draft& draft) { return edits::PasteClips(draft, copied, track, 20.0); }).at(0)), grid);
		apply([&](Draft& draft) { return edits::AddMIDIClip(draft, track, 1.0, 1.0, "Hole"); });
		EXPECT_EQ(getGrid(document.Get().tracks[0]->clips[2]->id), grid);

		const TrackID twin = apply([&](Draft& draft) { return edits::DuplicateTracks(draft, {track}); }).at(0);
		const Track& copy = *find::TrackByID(document.Get(), twin);
		const TrackView& look = document.view.tracks.at(twin);
		EXPECT_TRUE(look.folded);
		EXPECT_EQ(look.height, 90.0f);
		EXPECT_EQ(look.shown.owner.value, copy.devices[0]->id.value);
		EXPECT_EQ(document.view.devices.at(copy.devices[0]->id).Get("folded", 0.0), 1.0);
		EXPECT_EQ(getGrid(copy.clips[0]->id), grid);
		const DeviceID second = apply([&](Draft& draft) { return edits::DuplicateDevices(draft, {device->id}); }).at(0);
		EXPECT_EQ(document.view.devices.at(second).Get("folded", 0.0), 1.0);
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
