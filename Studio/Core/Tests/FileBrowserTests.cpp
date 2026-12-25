#include "Base/File.h"
#include "Base/Text.h"
#include "Library/FileBrowser.h"
#include "Stage.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <format>

namespace daw::test {
	namespace {
		class BrowserTest : public ::testing::Test {
		protected:
			void SetUp() override {
				mFolder = std::filesystem::temp_directory_path() / std::format("msdaw browser {}", ::testing::UnitTest::GetInstance()->current_test_info()->name());
				std::filesystem::remove_all(mFolder);
				std::filesystem::create_directories(mFolder / "Drums" / "Old");
				std::filesystem::create_directories(mFolder / "Bass");
				for (const char* file : {"Kick 10.wav", "kick 2.WAV", "notes.txt", "Song.msdaw", "Drums/Snare.flac", "Drums/Old/Snare 1.mid", "Bass/Sub.mp3"})
					ASSERT_TRUE(WriteFileAtomic(mFolder / file, "x"));
				mBrowser.AddRoot(mFolder);
			}
			void TearDown() override {
				std::error_code error;
				std::filesystem::remove_all(mFolder, error);
			}

			std::string GetRows() {
				mBackground.Drain();
				std::string text;
				for (const FileBrowser::Row& row : mBrowser.GetRows())
					text += std::string(row.depth, '>') + row.name + "|";
				return text;
			}
			std::string GetRoot() const { return PathText(mFolder.filename()) + "|"; }

			std::filesystem::path mFolder;
			Background mBackground;
			FileBrowser mBrowser{mBackground};
		};
	}

	TEST(FileKinds, ByExtension) {
		EXPECT_EQ(ClassifyFile("a/Kick.WAV"), FileKind::Audio);
		EXPECT_EQ(ClassifyFile("Pad.ogg"), FileKind::Audio);
		EXPECT_EQ(ClassifyFile("Riff.midi"), FileKind::MIDI);
		EXPECT_EQ(ClassifyFile("Song.msdaw"), FileKind::Project);
		EXPECT_FALSE(ClassifyFile("Readme.txt").has_value());
		EXPECT_FALSE(ClassifyFile("wav").has_value());
		EXPECT_FALSE(ClassifyFile("Kick.wav.txt").has_value());
		EXPECT_EQ(ClassifyFile(TextPath("C:/a/Drüm.flac")), FileKind::Audio);
		EXPECT_TRUE(GetAudioPattern().starts_with("*.wav;*.flac;"));
	}

	TEST(FileKinds, SortsNumbersNaturally) {
		EXPECT_TRUE(IsNameBefore("Kick 2", "kick 10"));
		EXPECT_FALSE(IsNameBefore("kick 10", "Kick 2"));
		EXPECT_TRUE(IsNameBefore("Kick 009", "Kick 10"));
		EXPECT_TRUE(IsNameBefore("Kick", "Kick 1"));
		EXPECT_TRUE(IsNameBefore("a", "B"));
		EXPECT_FALSE(IsNameBefore("Same", "same"));
		EXPECT_FALSE(IsNameBefore("same", "Same"));
	}

	TEST_F(BrowserTest, OpensFoldersInPlace) {
		EXPECT_EQ(GetRows(), GetRoot());
		mBrowser.SetOpen(mFolder, true);
		EXPECT_EQ(GetRows(), GetRoot() + ">Bass|>Drums|>kick 2.WAV|>Kick 10.wav|>Song.msdaw|");
		mBrowser.SetOpen(mFolder / "Drums", true);
		EXPECT_EQ(GetRows(), GetRoot() + ">Bass|>Drums|>>Old|>>Snare.flac|>kick 2.WAV|>Kick 10.wav|>Song.msdaw|");
		mBrowser.SetOpen(mFolder, false);
		EXPECT_EQ(GetRows(), GetRoot());
		mBrowser.SetOpen(mFolder, true);
		EXPECT_EQ(GetRows(), GetRoot() + ">Bass|>Drums|>>Old|>>Snare.flac|>kick 2.WAV|>Kick 10.wav|>Song.msdaw|");
	}

	TEST_F(BrowserTest, ReportsEmptyFolders) {
		std::filesystem::create_directories(mFolder / "Bass" / "None");
		ASSERT_TRUE(WriteFileAtomic(mFolder / "Bass" / "None" / "notes.txt", "x"));
		mBrowser.SetOpen(mFolder, true);
		mBrowser.SetOpen(mFolder / "Bass", true);
		const auto isEmpty = [&](const char* name) {
			mBackground.Drain();
			const std::vector<FileBrowser::Row>& rows = mBrowser.GetRows();
			return std::ranges::find(rows, name, &FileBrowser::Row::name)->empty;
		};
		EXPECT_FALSE(isEmpty("None"));
		mBrowser.SetOpen(mFolder / "Bass" / "None", true);
		EXPECT_TRUE(isEmpty("None"));
		EXPECT_FALSE(isEmpty("Bass"));
	}

	TEST_F(BrowserTest, FollowsDiskChanges) {
		mBrowser.SetOpen(mFolder, true);
		mBrowser.SetOpen(mFolder / "Bass", true);
		EXPECT_EQ(GetRows(), GetRoot() + ">Bass|>>Sub.mp3|>Drums|>kick 2.WAV|>Kick 10.wav|>Song.msdaw|");
		ASSERT_TRUE(WriteFileAtomic(mFolder / "Bass" / "Reese.wav", "x"));
		std::filesystem::remove(mFolder / "Song.msdaw");
		const u32 revision = mBrowser.GetRevision();
		mBrowser.Refresh();
		EXPECT_EQ(GetRows(), GetRoot() + ">Bass|>>Reese.wav|>>Sub.mp3|>Drums|>kick 2.WAV|>Kick 10.wav|");
		EXPECT_NE(mBrowser.GetRevision(), revision);
		std::filesystem::remove_all(mFolder);
		mBrowser.Refresh(mFolder);
		EXPECT_EQ(GetRows(), GetRoot());
		EXPECT_TRUE(mBrowser.GetRows()[0].missing);
	}

	TEST_F(BrowserTest, RootsAreUnique) {
		EXPECT_FALSE(mBrowser.AddRoot(mFolder));
		EXPECT_FALSE(mBrowser.AddRoot(mFolder / "Song.msdaw"));
		EXPECT_TRUE(mBrowser.AddRoot(mFolder / "Bass"));
		EXPECT_EQ(GetRows(), GetRoot() + "Bass|");
		mBrowser.RemoveRoot(mFolder);
		EXPECT_EQ(GetRows(), "Bass|");
		EXPECT_FALSE(mBrowser.AddRoot(mFolder / "Bass" / ""));
		EXPECT_TRUE(mBrowser.IsRoot(mFolder / "Bass" / ""));
	}

	TEST_F(BrowserTest, RestoresMissingRoots) {
		const std::filesystem::path drive = mFolder / "Unplugged";
		EXPECT_FALSE(mBrowser.AddRoot(drive));
		mBrowser.RestoreRoot(drive);
		mBrowser.RestoreRoot(drive);
		mBrowser.SetOpen(drive, true);
		EXPECT_EQ(GetRows(), GetRoot() + "Unplugged|");
		EXPECT_TRUE(mBrowser.GetRows()[1].missing);
		std::filesystem::create_directories(drive / "Loops");
		mBrowser.Refresh();
		EXPECT_EQ(GetRows(), GetRoot() + "Unplugged|>Loops|");
	}

	TEST_F(BrowserTest, SearchMatchesAllWords) {
		mBrowser.SetSearch(" snare ");
		EXPECT_TRUE(mBrowser.IsSearching());
		EXPECT_EQ(GetRows(), "Snare 1.mid|Snare.flac|");
		EXPECT_FALSE(mBrowser.IsSearching());
		mBrowser.SetSearch("wav KICK 1");
		EXPECT_EQ(GetRows(), "Kick 10.wav|");
		mBrowser.SetSearch("sub");
		mBrowser.SetSearch("nothing like it");
		EXPECT_EQ(GetRows(), "");
		mBrowser.SetSearch("");
		EXPECT_EQ(GetRows(), GetRoot());
	}

	TEST_F(BrowserTest, SearchHasLimit) {
		for (u32 i = 0; i < FileBrowser::kMaxFound + 5; ++i)
			ASSERT_TRUE(WriteFileAtomic(mFolder / "Bass" / std::format("Hit {}.wav", i), "x"));
		mBrowser.SetSearch("hit");
		mBackground.Drain();
		EXPECT_EQ(mBrowser.GetRows().size(), FileBrowser::kMaxFound);
		EXPECT_TRUE(mBrowser.IsCut());
		EXPECT_TRUE(std::ranges::is_sorted(mBrowser.GetRows(), IsNameBefore, &FileBrowser::Row::name));
	}

	TEST_F(BrowserTest, SearchFollowsRoots) {
		mBrowser.SetSearch("snare");
		EXPECT_EQ(GetRows(), "Snare 1.mid|Snare.flac|");
		mBrowser.AddRoot(mFolder / "Drums");
		EXPECT_EQ(GetRows(), "Snare 1.mid|Snare.flac|");
		mBrowser.RemoveRoot(mFolder);
		EXPECT_EQ(GetRows(), "Snare 1.mid|Snare.flac|");
		mBrowser.RemoveRoot(mFolder / "Drums");
		EXPECT_EQ(GetRows(), "");
	}

	TEST_F(BrowserTest, SearchSkipsHiddenFiles) {
		std::filesystem::create_directories(mFolder / ".Trash");
		for (const char* file : {".Snare.wav", ".Trash/Snare 2.wav"})
			ASSERT_TRUE(WriteFileAtomic(mFolder / file, "x"));
		mBrowser.SetSearch("snare");
		EXPECT_EQ(GetRows(), IsHidden(mFolder / ".Trash") ? "Snare 1.mid|Snare.flac|" : ".Snare.wav|Snare 1.mid|Snare 2.wav|Snare.flac|");
	}

	TEST_F(BrowserTest, SearchIgnoresCase) {
		for (const char* file : {"Über.wav", "Бас.wav"})
			ASSERT_TRUE(WriteFileAtomic(mFolder / TextPath(file), "x"));
		for (const char* text : {"über", "ÜBER"}) {
			mBrowser.SetSearch(text);
			EXPECT_EQ(GetRows(), "Über.wav|");
		}
		mBrowser.SetSearch("бас");
		EXPECT_EQ(GetRows(), "Бас.wav|");
	}
}
