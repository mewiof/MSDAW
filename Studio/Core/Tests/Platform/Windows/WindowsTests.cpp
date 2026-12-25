#include "Desk.h"
#include "HostRig.h"

#include "Base/File.h"
#include "Base/Process.h"

#include <algorithm>
#include <format>
#include <map>
#include <string>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>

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

	TEST(WindowsProcess, ChecksProgramOfProcess) {
		std::map<u32, std::wstring> programs;
		const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		ASSERT_NE(list, INVALID_HANDLE_VALUE);
		PROCESSENTRY32W entry{};
		entry.dwSize = sizeof(entry);
		for (BOOL more = Process32FirstW(list, &entry); more; more = Process32NextW(list, &entry))
			programs[entry.th32ProcessID] = entry.szExeFile;
		CloseHandle(list);
		const std::wstring own = programs[GetProcessNumber()];
		std::erase_if(programs, [&](const auto& other) { return _wcsicmp(other.second.c_str(), own.c_str()) == 0; });
		ASSERT_GT(programs.size(), 5u);
		for (const auto& [number, program] : programs)
			EXPECT_FALSE(IsProcessRunning(number)) << number;
	}
}
