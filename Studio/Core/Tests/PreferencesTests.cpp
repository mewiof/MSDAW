#include "Base/File.h"
#include "Session/Preferences.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace daw::test {
	namespace {
		struct PreferencesTest : ::testing::Test {
			std::filesystem::path folder = std::filesystem::temp_directory_path() / "MSDAWPreferencesTest";

			PreferencesTest() { std::filesystem::remove_all(folder); }
			~PreferencesTest() override { std::filesystem::remove_all(folder); }
			Preferences Load() {
				Preferences preferences;
				preferences.Load(folder);
				return preferences;
			}
		};
	}

	TEST_F(PreferencesTest, RoundTrip) {
		EXPECT_EQ(Load(), Preferences());
		Preferences preferences;
		preferences.follow = true;
		preferences.followMode = Preferences::Follow::Page;
		preferences.ignoredInputs = {"Keys \"1\"", "Pad"};
		preferences.pluginFolders = {"D:\\Größe\\Plugins"};
		preferences.libraryFolders = {"C:\\Samples", "C:\\More Samples"};
		preferences.maximized = false;
		preferences.interfaceScale = 1.25f;
		preferences.panelHeight = 420.0f;
		preferences.exportFormat = 2;
		preferences.exportRate = 96000;
		preferences.controlChannel = true;
		preferences.AddRecent("C:\\Songs\\One.msdaw");
		ASSERT_TRUE(preferences.Save(folder));
		EXPECT_EQ(Load(), preferences);
	}

	TEST_F(PreferencesTest, ReadsLegacyConfig) {
		std::filesystem::create_directories(folder);
		ASSERT_TRUE(WriteFileAtomic(folder / "config.txt", "plugin_editors_native 0\r\nlibrary_collapsed 1\r\nbottom_panel_collapsed 0\nlibrary_preview 0\nlibrary_devices_split 0.4\nlibrary_folder C:\\My Samples\\Drums\nlibrary_folder D:\\Loops\n"));
		const Preferences preferences = Load();
		EXPECT_FALSE(preferences.nativeEditors);
		EXPECT_FALSE(preferences.libraryOpen);
		EXPECT_TRUE(preferences.panelOpen);
		EXPECT_FALSE(preferences.previewFiles);
		EXPECT_EQ(preferences.libraryFolders, (std::vector<std::string>{"C:\\My Samples\\Drums", "D:\\Loops"}));
		ASSERT_TRUE(Preferences().Save(folder));
		EXPECT_TRUE(Load().nativeEditors);
	}

	TEST_F(PreferencesTest, IgnoresInvalidValues) {
		std::filesystem::create_directories(folder);
		ASSERT_TRUE(WriteFileAtomic(folder / "Settings.json", "{\"panelHeight\": -5, \"interfaceScale\": \"big\", \"exportFormat\": 99, \"pluginFolders\": [1, \"C:\\\\A\"]}"));
		const Preferences preferences = Load();
		EXPECT_EQ(preferences.panelHeight, 100.0f);
		EXPECT_EQ(preferences.interfaceScale, 1.0f);
		EXPECT_EQ(preferences.exportFormat, 2u);
		EXPECT_EQ(preferences.pluginFolders, std::vector<std::string>{"C:\\A"});
		ASSERT_TRUE(WriteFileAtomic(folder / "Settings.json", "{\"panelHeight\":"));
		EXPECT_EQ(Load(), Preferences());
	}

	TEST_F(PreferencesTest, SplitsKeepTheirRange) {
		Preferences preferences;
		preferences.devicesSplit = 0.05f;
		preferences.pluginsSplit = 0.95f;
		ASSERT_TRUE(preferences.Save(folder));
		EXPECT_EQ(Load(), preferences);
	}

	TEST_F(PreferencesTest, ReadsByteOrderMark) {
		std::filesystem::create_directories(folder);
		ASSERT_TRUE(WriteFileAtomic(folder / "Settings.json", "\xEF\xBB\xBF{\"panelHeight\": 420}"));
		EXPECT_EQ(Load().panelHeight, 420.0f);
	}

	TEST_F(PreferencesTest, DamagedFileGetsCopied) {
		const std::string text = "{\"panelHeight\": 420,}";
		std::filesystem::create_directories(folder);
		ASSERT_TRUE(WriteFileAtomic(folder / "Settings.json", text));
		ASSERT_TRUE(Load().Save(folder));
		std::string copy;
		ASSERT_TRUE(ReadFile(folder / "Settings.damaged.json", copy));
		EXPECT_EQ(copy, text);
	}

	TEST_F(PreferencesTest, DoesntOverwriteUnreadFile) {
		std::filesystem::create_directories(folder / "Settings.json");
		const Preferences preferences = Load();
		std::filesystem::remove(folder / "Settings.json");
		EXPECT_FALSE(preferences.Save(folder));
		EXPECT_FALSE(std::filesystem::exists(folder / "Settings.json"));
		EXPECT_TRUE(Load().Save(folder));
	}

	TEST(RecentTest, NewestFirstWithoutDuplicates) {
		Preferences preferences;
		for (u32 i = 0; i < 12; ++i)
			preferences.AddRecent("C:\\Songs\\" + std::to_string(i) + ".msdaw");
		ASSERT_EQ(preferences.recentProjects.size(), Preferences::kMaxRecent);
		preferences.AddRecent("c:\\songs\\5.msdaw");
		EXPECT_EQ(preferences.recentProjects.size(), Preferences::kMaxRecent);
		EXPECT_EQ(preferences.recentProjects[0], "c:\\songs\\5.msdaw");
		EXPECT_EQ(preferences.recentProjects[1], "C:\\Songs\\11.msdaw");
	}
}
