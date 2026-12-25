#include "Base/File.h"
#include "Base/Text.h"
#include "Library/FileSearch.h"
#include "Library/FolderWalk.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <format>

namespace daw::test {
	namespace {
		class FileSearchTest : public ::testing::Test {
		protected:
			void SetUp() override {
				mFolder = std::filesystem::temp_directory_path() / std::format("msdaw search {}", ::testing::UnitTest::GetInstance()->current_test_info()->name());
				std::filesystem::remove_all(mFolder);
				for (const char* file : {"Kick.wav", "Pack/Drums/Kick.wav", "Pack/Drums/Snare.wav", "Pack/Bass/kick.WAV", "Other/Größe.flac"}) {
					std::filesystem::create_directories((mFolder / TextPath(file)).parent_path());
					ASSERT_TRUE(WriteFileAtomic(mFolder / TextPath(file), "x"));
				}
			}
			void TearDown() override {
				std::error_code error;
				std::filesystem::remove_all(mFolder, error);
			}

			std::string Find(const std::vector<std::string>& missing) {
				std::string text;
				for (const MovedFile& file : FindMovedFiles(mFolder, missing))
					text += PathText(TextPath(file.from).filename()) + "=" + ToUTF8(file.to.lexically_relative(mFolder).generic_u16string()) + " ";
				return text;
			}

			std::filesystem::path mFolder;
		};
	}

	TEST_F(FileSearchTest, FindsByNameInSubfolders) {
		EXPECT_EQ(Find({"D:\\Gone\\Snare.wav", "D:\\Gone\\Größe.flac"}), "Snare.wav=Pack/Drums/Snare.wav Größe.flac=Other/Größe.flac ");
		EXPECT_EQ(Find({"D:\\Gone\\Clap.wav"}), "");
	}

	TEST_F(FileSearchTest, PrefersMatchingFolders) {
		EXPECT_EQ(Find({"D:\\Pack\\Drums\\Kick.wav"}), "Kick.wav=Pack/Drums/Kick.wav ");
		EXPECT_EQ(Find({"D:\\Pack\\Bass\\Kick.wav"}), "Kick.wav=Pack/Bass/kick.WAV ");
	}

	TEST_F(FileSearchTest, SeparatesEqualNames) {
		EXPECT_EQ(Find({"D:\\Pack\\Drums\\Kick.wav", "D:\\Pack\\Bass\\Kick.wav"}), "Kick.wav=Pack/Drums/Kick.wav Kick.wav=Pack/Bass/kick.WAV ");
	}

	TEST_F(FileSearchTest, FollowsKnownMoves) {
		const auto follow = [&](const char* from, const char* to, const std::vector<std::string>& missing) {
			std::string text;
			for (const MovedFile& file : FollowMovedFile({from, mFolder / to}, missing))
				text += PathText(TextPath(file.from).filename()) + "=" + ToUTF8(file.to.lexically_relative(mFolder).generic_u16string()) + " ";
			return text;
		};
		EXPECT_EQ(follow("D:\\Pack\\Drums\\Snare.wav", "Pack/Drums/Snare.wav", {"D:\\Pack\\Drums\\Snare.wav", "D:\\Pack\\Bass\\kick.WAV", "D:\\Pack\\Bass\\Sub.wav"}), "kick.WAV=Pack/Bass/kick.WAV ");
		EXPECT_EQ(follow("D:\\Old\\Snare.wav", "Pack/Drums/Snare.wav", {"C:\\Else\\Kick.wav"}), "Kick.wav=Pack/Drums/Kick.wav ");
		EXPECT_EQ(follow("D:\\Old\\Snare.wav", "Pack/Drums/Snare.wav", {"C:\\Else\\Clap.wav"}), "");
	}

	TEST_F(FileSearchTest, StopsWhenCanceled) {
		const std::atomic<bool> cancel(true);
		EXPECT_TRUE(FindMovedFiles(mFolder, {"D:\\Gone\\Snare.wav"}, &cancel).empty());
	}

	TEST_F(FileSearchTest, MissingFolder) {
		EXPECT_TRUE(FindMovedFiles(mFolder / "Nothing", {"Snare.wav"}).empty());
	}

	TEST_F(FileSearchTest, SkipsUnreadableFolder) {
		std::filesystem::path bad = mFolder / "Pack" / "Closed";
		std::filesystem::path made = bad;
		std::error_code error;
		if (std::filesystem::path::preferred_separator == '\\') {
			made = "\\\\?\\";
			made += bad;
			std::filesystem::create_directory(made);
			for (std::filesystem::path deep = made; deep.native().size() < 330;)
				std::filesystem::create_directory(deep /= std::string(60, 'n'));
		} else {
			std::filesystem::create_directory(bad);
			std::filesystem::permissions(bad, std::filesystem::perms::none);
		}
		std::vector<std::string> names;
		EXPECT_TRUE(WalkFolder(mFolder, [&](const std::filesystem::directory_entry& entry, bool isFolder) {
			if (!isFolder)
				names.push_back(PathText(entry.path().filename()));
			return Walk::Enter;
		}));
		std::ranges::sort(names);
		EXPECT_EQ(names, (std::vector<std::string>{"Größe.flac", "Kick.wav", "Kick.wav", "Snare.wav", "kick.WAV"}));
		EXPECT_FALSE(WalkFolder(mFolder, [](const std::filesystem::directory_entry&, bool) { return Walk::Stop; }));
		std::filesystem::permissions(made, std::filesystem::perms::owner_all, error);
		std::filesystem::remove_all(made, error);
	}
}
