#include "Base/File.h"
#include "Base/Text.h"
#include "SessionRig.h"

#include <gtest/gtest.h>

namespace daw::test {
	namespace {
		constexpr const char* kDead = "3";

		void Bury(const std::filesystem::path& folder) {
			std::vector<std::filesystem::path> files;
			for (const auto& entry : std::filesystem::directory_iterator(folder))
				files.push_back(entry.path());
			for (const std::filesystem::path& file : files)
				std::filesystem::rename(file, folder / (kDead + file.extension().string()));
		}

		usize Count(const std::filesystem::path& folder) {
			std::error_code error;
			usize count = 0;
			for (const auto& entry : std::filesystem::directory_iterator(folder, error))
				count += entry.is_regular_file();
			return count;
		}

		void WriteCopy(SessionRig& rig) {
			rig.seconds += Recovery::kInterval;
			rig.Tick(5);
			rig.session.GetBackground().Drain();
			rig.Tick();
		}
	}

	HIDDEN_TEST(RecoveryTest, RestoresUnsavedWork) {
		SessionRig rig;
		const std::filesystem::path folder = rig.folder / "Recovery";
		const TrackID track = rig.AddTrack("Lead");
		const DeviceID device = rig.AddPlugin(track, "TestVST3.vst3");
		rig.Settle();
		const std::filesystem::path path = rig.folder / "Song.msdaw";
		ASSERT_TRUE(rig.session.Save(path));
		rig.seconds += Recovery::kInterval * 2;
		rig.Tick();
		EXPECT_EQ(Count(folder), 0u);

		rig.Do(device, TestPluginAct::Edit, 1, 0.3);
		rig.Tick();
		rig.seconds += Recovery::kInterval;
		rig.Tick(3);
		rig.session.GetBackground().Drain();
		EXPECT_EQ(Count(folder), 2u);
		EXPECT_TRUE(rig.GetDocument().IsModified());

		Bury(folder);
		SessionRig other;
		std::filesystem::create_directories(other.folder / "Recovery");
		for (const auto& entry : std::filesystem::directory_iterator(folder))
			std::filesystem::copy(entry.path(), other.folder / "Recovery" / entry.path().filename());
		const std::vector<Recovery::Copy> copies = other.session.GetRecovery().Find();
		ASSERT_EQ(copies.size(), 1u);
		EXPECT_EQ(copies[0].name, "Song");
		EXPECT_EQ(copies[0].original, path);
		std::vector<std::string> warnings;
		ASSERT_TRUE(other.session.Restore(copies[0], warnings));
		EXPECT_TRUE(warnings.empty());
		other.Settle();
		EXPECT_TRUE(other.GetDocument().IsModified());
		EXPECT_EQ(other.GetDocument().GetPath(), path);
		EXPECT_NEAR(other.GetPlugin(SessionRig::FindPlugin(other.Get())).GetValue(1), 0.3, 1e-6);

		EXPECT_EQ(other.session.GetRecovery().Find().size(), 1u);
		other.seconds += Recovery::kInterval;
		other.Tick(3);
		other.session.GetBackground().Drain();
		EXPECT_EQ(other.session.GetRecovery().Find().size(), 0u);
		EXPECT_EQ(Count(other.folder / "Recovery"), 2u);
		ASSERT_TRUE(other.session.Save(other.folder / "Song.msdaw"));
		other.Tick();
		EXPECT_EQ(Count(other.folder / "Recovery"), 0u);
	}

	TEST(RecoveryTest, DiscardDeletesCopy) {
		SessionRig rig;
		rig.AddTrack();
		rig.Tick();
		rig.seconds += Recovery::kInterval;
		rig.Tick(2);
		rig.session.New();
		rig.session.GetBackground().Drain();
		EXPECT_EQ(Count(rig.folder / "Recovery"), 0u);
	}

	TEST(RecoveryTest, NumberAloneIsNotTheSameApp) {
		SessionRig rig({}, [](const std::filesystem::path& folder) {
			std::filesystem::create_directories(folder / "Recovery");
			for (const std::string& name : {std::format("{}-1.msdaw", GetProcessNumber()), std::string("Notes.msdaw")})
				EXPECT_TRUE(SaveProject(folder / "Recovery" / name, *MakeProject(), {}));
		});
		EXPECT_EQ(rig.session.GetRecovery().Find().size(), 1u);
		rig.AddTrack();
		WriteCopy(rig);
		WriteCopy(rig);
		EXPECT_EQ(Count(rig.folder / "Recovery"), 4u);
		rig.session.New();
		EXPECT_EQ(Count(rig.folder / "Recovery"), 2u);
		EXPECT_EQ(rig.session.GetRecovery().Find().size(), 1u);
	}

	TEST(LoadGuardTest, CrashedPluginIsNotReloaded) {
		SessionRig rig;
		const std::string plugin = MakeRef(VST2("TestVST2")).path;
		std::filesystem::path folder = rig.folder / "Guard";
		std::filesystem::create_directories(folder);
		ASSERT_TRUE(WriteFileAtomic(folder / "Loading 3.txt", plugin));
		LoadGuard running(folder);
		EXPECT_FALSE(running.Begin(plugin));
		ASSERT_TRUE(running.Begin("Other.dll"));
		std::string mark;
		ASSERT_TRUE(ReadFile(folder / std::format("Loading {}.txt", GetProcessNumber()), mark));
		EXPECT_EQ(mark, "Other.dll");
		LoadGuard guard(folder);
		running.End();
		EXPECT_FALSE(guard.Begin(plugin));
		EXPECT_TRUE(guard.Begin("Other.dll"));
		guard.End();
		guard.Trust(plugin);
		EXPECT_TRUE(guard.Begin(plugin));
		guard.End();
		LoadGuard later(folder);
		EXPECT_TRUE(later.Begin(plugin));
		later.End();
	}

	TEST(LoadGuardTest, UserCanRetryPlugin) {
		SessionRig rig({}, [](const std::filesystem::path& folder) { (void)WriteFileAtomic(folder / "Loading 3.txt", MakeRef(VST2("TestVST2")).path); });
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), VST2("TestVST2"));
		rig.Tick(3);
		EXPECT_EQ(rig.session.GetPlugins().GetState(device), PluginHost::State::Failed);
		EXPECT_FALSE(rig.session.GetPlugins().GetError(device).empty());
		rig.session.RetryPlugin(device);
		rig.Settle();
		EXPECT_EQ(rig.session.GetPlugins().GetState(device), PluginHost::State::Running);
		for (const auto& entry : std::filesystem::directory_iterator(rig.folder))
			EXPECT_FALSE(PathText(entry.path().filename()).starts_with("Loading"));
	}
}
