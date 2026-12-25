#include "Base/File.h"
#include "Base/Process.h"
#include "Host/PluginCatalog.h"
#include "Host/PluginScanner.h"
#include "HostRig.h"

#include <chrono>
#include <thread>

namespace daw::test {
	namespace {
		class ScanDesk {
		public:
			ScanDesk() : folder(MakeFolder()) {}
			~ScanDesk() {
				std::error_code error;
				std::filesystem::remove_all(folder, error);
			}

			void Add(const std::string& name, const std::string& as = {}) { std::filesystem::copy(kPlugins / name, folder / (as.empty() ? name : as), std::filesystem::copy_options::recursive); }
			void Start(PluginScanner::Depth depth = PluginScanner::Depth::Changed, f64 timeout = 20.0) {
				PluginScanner::Settings settings;
				settings.folders = {folder, folder / "More", folder / "Nowhere"};
				settings.worker = TextPath(MSDAW_TEST_CONSOLE);
				settings.depth = depth;
				settings.timeoutSeconds = timeout;
				scanner.Start(catalog, std::move(settings));
			}
			u32 Finish() {
				while (scanner.IsRunning()) {
					scanner.Update(catalog);
					std::this_thread::sleep_for(std::chrono::milliseconds(2));
				}
				return scanner.GetProgress().done;
			}
			u32 Scan(PluginScanner::Depth depth = PluginScanner::Depth::Changed) {
				Start(depth);
				return Finish();
			}
			std::string Describe() const {
				std::string text;
				for (const PluginInfo& info : catalog.GetPlugins())
					text += std::format("{}{}{}", text.empty() ? "" : ", ", info.ref.name, info.ref.instrument ? "!" : "");
				return text;
			}
			std::string GetError(const std::string& name) const {
				const ScannedFile* file = catalog.Find(PathText(folder / name));
				return file ? file->error : "unknown";
			}

			std::filesystem::path folder;
			PluginCatalog catalog;
			PluginScanner scanner;
		private:
			static std::filesystem::path MakeFolder() {
				static u32 sCount = 0;
				const std::filesystem::path folder = std::filesystem::temp_directory_path() / std::format("MSDAWScan{}-{}", GetProcessNumber(), ++sCount);
				std::filesystem::create_directories(folder / "More");
				return folder;
			}
		};
	}

	TEST(PluginScan, FindsPlugins) {
		ScanDesk desk;
		desk.Add(VST2("TestVST2"));
		desk.Add(VST2("Synth"), "More/" + VST2("Synth"));
		desk.Add(VST2("Shell"));
		desk.Add("Bundle.vst3");
		std::filesystem::copy_file(GetSystemLibrary(), desk.folder / VST2("System"));
		ASSERT_TRUE(WriteFileAtomic(desk.folder / VST2("Text"), "hello"));
		EXPECT_FALSE(desk.scanner.IsRunning());
		EXPECT_EQ(desk.Scan(), 4u);
		EXPECT_FALSE(desk.scanner.IsRunning());
		EXPECT_EQ(desk.Describe(), "Test Effect, Test Effect, Test First, Test Second, Test Synth!, Test Synth!");
		EXPECT_EQ(desk.GetError(VST2("System")), "unknown");
		EXPECT_EQ(desk.GetError(VST2("TestVST2")), "");
		const auto bundle = std::find_if(desk.catalog.GetPlugins().begin(), desk.catalog.GetPlugins().end(), [](const PluginInfo& info) { return info.ref.classID == kSynthID; });
		ASSERT_NE(bundle, desk.catalog.GetPlugins().end());
		EXPECT_EQ(bundle->ref.format, PluginFormat::VST3);
		EXPECT_EQ(bundle->ref.path, PathText(desk.folder / "Bundle.vst3" / "Contents" / GetBundleFolder() / ("Bundle" + std::string(GetBundleExtension()))));
		EXPECT_EQ(bundle->vendor, "MSDAW Tests");
		EXPECT_EQ(bundle->version, "1.2.3");
		Status status;
		EXPECT_NE(OpenPlugin(bundle->ref, nullptr, 48000.0, false, status), nullptr) << status.message;
	}

	TEST(PluginScan, BadFileDoesntStopScan) {
		ScanDesk desk;
		desk.Add(VST2("Crash"));
		desk.Add(VST2("Hang"));
		desk.Add(VST2("TestVST2"));
		desk.Start(PluginScanner::Depth::Changed, 10.0);
		EXPECT_EQ(desk.Finish(), 3u);
		EXPECT_EQ(desk.Describe(), "Test Effect");
		EXPECT_NE(desk.GetError(VST2("Crash")), "");
		EXPECT_NE(desk.GetError(VST2("Hang")), "");
		EXPECT_EQ(desk.Scan(), 0u);
		EXPECT_EQ(desk.Describe(), "Test Effect");
	}

	TEST(PluginScan, RescansOnlyChangedFiles) {
		ScanDesk desk;
		desk.Add(VST2("TestVST2"));
		desk.Add(VST2("Synth"));
		EXPECT_EQ(desk.Scan(), 2u);
		const u32 revision = desk.catalog.GetRevision();
		EXPECT_EQ(desk.Scan(), 0u);
		EXPECT_EQ(desk.catalog.GetRevision(), revision);
		std::filesystem::remove(desk.folder / VST2("Synth"));
		desk.Add(VST2("Shell"), VST2("Synth"));
		std::filesystem::last_write_time(desk.folder / VST2("Synth"), std::filesystem::file_time_type::clock::now() + std::chrono::seconds(10));
		std::filesystem::remove(desk.folder / VST2("TestVST2"));
		EXPECT_EQ(desk.Scan(), 1u);
		EXPECT_EQ(desk.Describe(), "Test Synth!");
		EXPECT_EQ(desk.GetError(VST2("TestVST2")), "unknown");
		EXPECT_EQ(desk.Scan(PluginScanner::Depth::Everything), 1u);
	}

	TEST(PluginScan, FollowsLinks) {
		ScanDesk desk;
		ScanDesk other;
		desk.Add(VST2("TestVST2"));
		other.Add(VST2("Synth"));
		LinkFolder(desk.folder / "Link", other.folder);
		LinkFolder(other.folder / "Back", desk.folder);
		EXPECT_EQ(desk.Scan(), 2u);
		EXPECT_EQ(desk.Describe(), "Test Effect, Test Synth!");
		EXPECT_EQ(desk.GetError("Link/" + VST2("Synth")), "");
		EXPECT_EQ(desk.Scan(), 0u);
		std::filesystem::remove(other.folder / "Back");
		std::filesystem::remove(desk.folder / "Link");
	}

	TEST(PluginScan, UnreadableFoldersArentGone) {
		ScanDesk desk;
		desk.Add(VST2("TestVST2"));
		desk.Add(VST2("Synth"), "More/" + VST2("Synth"));
		EXPECT_EQ(desk.Scan(), 2u);
		SetReadable(desk.folder / "More", false);
		EXPECT_EQ(desk.Scan(), 0u);
		EXPECT_EQ(desk.Describe(), "Test Effect, Test Synth!");
		SetReadable(desk.folder / "More", true);
		std::filesystem::remove(desk.folder / "More" / VST2("Synth"));
		desk.Scan();
		EXPECT_EQ(desk.Describe(), "Test Effect");
	}

	TEST(PluginScan, StopsAndRestarts) {
		ScanDesk desk;
		desk.Add(VST2("Hang"));
		desk.Add(VST2("TestVST2"));
		desk.Start();
		desk.Start();
		EXPECT_TRUE(desk.scanner.IsRunning());
		const auto before = std::chrono::steady_clock::now();
		desk.scanner.Cancel();
		EXPECT_FALSE(desk.scanner.IsRunning());
		EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds(6));
		desk.scanner.Update(desk.catalog);
		EXPECT_EQ(desk.GetError(VST2("Hang")), "unknown");
		desk.Start();
	}

	TEST(PluginScan, MissingWorkerStoresNothing) {
		ScanDesk desk;
		desk.Add(VST2("TestVST2"));
		PluginScanner::Settings settings;
		settings.folders = {desk.folder};
		settings.worker = desk.folder / "Nothing.exe";
		desk.scanner.Start(desk.catalog, std::move(settings));
		desk.Finish();
		EXPECT_EQ(desk.GetError(VST2("TestVST2")), "unknown");
	}

	TEST(PluginCatalogTest, CatalogRoundTrips) {
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "MSDAWPlugins.json";
		ScannedFile file;
		file.path = "C:/Plugins/Lärm.dll";
		file.stamp = {1234567890123, -5};
		file.plugins.push_back({{PluginFormat::VST2, file.path, "74737431", "Lärm \"2\"", true}, "Vendor", "1.0", ""});
		ScannedFile broken;
		broken.path = "C:/Plugins/Broken.vst3";
		broken.error = "it crashed";
		PluginCatalog catalog;
		catalog.Merge({file, broken});
		ASSERT_TRUE(catalog.Save(path));
		PluginCatalog loaded;
		ASSERT_TRUE(loaded.Load(path));
		std::filesystem::remove(path);
		ASSERT_EQ(loaded.GetFiles().size(), 2u);
		EXPECT_EQ(loaded.Find(broken.path)->error, "it crashed");
		EXPECT_EQ(loaded.Find(file.path)->stamp, file.stamp);
		ASSERT_EQ(loaded.GetPlugins().size(), 1u);
		EXPECT_EQ(loaded.GetPlugins()[0].ref, file.plugins[0].ref);
		EXPECT_EQ(loaded.GetPlugins()[0].vendor, "Vendor");
		EXPECT_FALSE(loaded.Load(path));
	}

	TEST(PluginCatalogTest, FindsMovedPlugin) {
		PluginCatalog catalog;
		ScannedFile older;
		older.path = "D:/New/Synth.dll";
		older.plugins.push_back({{PluginFormat::VST2, older.path, {}, "Synth", true}, {}, {}, {}});
		ScannedFile newer;
		newer.path = "D:/New/Pack.vst3";
		newer.plugins.push_back({{PluginFormat::VST3, newer.path, "AAAA", "One", false}, {}, {}, {}});
		newer.plugins.push_back({{PluginFormat::VST3, newer.path, "BBBB", "Two", false}, {}, {}, {}});
		catalog.Merge({older, newer});
		EXPECT_EQ(catalog.Locate({PluginFormat::VST2, "C:/Old/synth.dll", {}, {}, false})->path, older.path);
		EXPECT_EQ(catalog.Locate({PluginFormat::VST2, "/usr/lib/vst/Synth.so", {}, {}, false})->path, older.path);
		EXPECT_EQ(catalog.Locate({PluginFormat::VST3, "C:/Old/Other.vst3", "BBBB", {}, false})->name, "Two");
		EXPECT_FALSE(catalog.Locate({PluginFormat::VST3, "D:/New/Pack.vst3", "CCCC", {}, false}).has_value());
		EXPECT_FALSE(catalog.Locate({PluginFormat::VST2, "C:/Old/Bass.dll", {}, {}, false}).has_value());
	}
}
