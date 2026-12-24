#include "Base/File.h"
#include "Base/Process.h"
#include "Base/Text.h"

#include <gtest/gtest.h>

#include <sys/stat.h>
#include <unistd.h>

#include <format>

namespace daw::test {
	TEST(LinuxText, ConvertsWindowsPaths) {
		EXPECT_EQ(TextPath("C:\\Samples\\Kick.wav").filename(), "Kick.wav");
		EXPECT_EQ(TextPath("\\\\Server\\Share\\Kick.wav").filename(), "Kick.wav");
		EXPECT_EQ(TextPath("/home/me/a\\b.wav").filename(), "a\\b.wav");
	}

	TEST(LinuxText, OldTextIsWindows1252) {
		EXPECT_EQ(CleanText("L\xE4rm \x80 \x99"), "Lärm € ™");
	}

	TEST(LinuxFile, KeepsLinksAndPermissions) {
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / std::format("msdaw-links-{}", getpid());
		std::filesystem::create_directories(folder / "Real");
		ASSERT_TRUE(WriteFileAtomic(folder / "Real" / "a.txt", "one"));
		chmod((folder / "Real" / "a.txt").c_str(), 0640);
		std::filesystem::create_symlink("Real/a.txt", folder / "a.txt");
		ASSERT_TRUE(WriteFileAtomic(folder / "a.txt", "two"));
		EXPECT_TRUE(std::filesystem::is_symlink(folder / "a.txt"));
		std::string text;
		ASSERT_TRUE(ReadFile(folder / "Real" / "a.txt", text));
		EXPECT_EQ(text, "two");
		EXPECT_EQ(std::filesystem::status(folder / "Real" / "a.txt").permissions(), (std::filesystem::perms)0640);
		EXPECT_FALSE(ReadFile(folder, text));
		std::filesystem::remove_all(folder);
	}

	TEST(LinuxProcess, ChecksProgramOfProcess) {
		EXPECT_TRUE(IsProcessRunning(GetProcessNumber()));
		EXPECT_FALSE(IsProcessRunning((u32)getppid()));
		EXPECT_FALSE(IsProcessRunning(0));
	}
}
