#include "Desk.h"
#include "HostRig.h"

#include "Base/File.h"

#include <format>
#include <string>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace daw::test {
	TEST(WindowsFile, WaitsForOtherApps) {
		const std::filesystem::path path = std::filesystem::temp_directory_path() / std::format("MSDAWBusy{}.txt", GetCurrentProcessId());
		ASSERT_TRUE(WriteFileAtomic(path, "old"));
		const auto open = [&] { return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); };
		std::string text;
		HANDLE scanner = open();
		std::thread scan([&] {
			Sleep(120);
			CloseHandle(scanner);
		});
		EXPECT_TRUE(WriteFileAtomic(path, "new"));
		scan.join();
		(void)ReadFile(path, text);
		EXPECT_EQ(text, "new");

		scanner = open();
		EXPECT_FALSE(WriteFileAtomic(path, "newer"));
		CloseHandle(scanner);
		(void)ReadFile(path, text);
		EXPECT_EQ(text, "new");
		EXPECT_FALSE(std::filesystem::exists(GetTemporaryPath(path)));
		std::filesystem::remove(path);
	}
}
