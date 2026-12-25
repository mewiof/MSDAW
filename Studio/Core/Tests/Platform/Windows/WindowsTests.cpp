#include "Desk.h"
#include "HostRig.h"

#include "Base/File.h"
#include "Base/Process.h"
#include "Host/PluginCatalog.h"
#include "Host/PluginScanner.h"
#include "Host/SystemLoop.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <map>
#include <string>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>

namespace daw::test {
	HIDDEN_TEST(WindowsEditor, MaximizedViewFollowsConstraint) {
		HostRig rig("TestVST3.vst3");
		ASSERT_TRUE(rig.plugin->OpenEditor({}));
		const EditorWindow::Scope scope(*rig.plugin->GetWindow());
		const HWND window = (HWND)rig.plugin->GetWindow()->GetHandle();
		const auto expect = [&](std::array<i32, 2> size) {
			PumpMessages();
			rig.plugin->IdleEditor();
			EXPECT_EQ(rig.plugin->GetWindow()->GetSize(), size);
			EXPECT_EQ(rig.log->viewWidth, size[0]);
			EXPECT_EQ(rig.log->viewHeight, size[1]);
		};
		DragBottom(window, 40);
		expect({400, 200});
		ShowWindow(window, SW_MAXIMIZE);
		PumpMessages();
		EXPECT_GT(rig.log->viewHeight, 200);
		expect({rig.log->viewHeight * 2, rig.log->viewHeight});
		ShowWindow(window, SW_RESTORE);
		expect({400, 200});
		ShowWindow(window, SW_MINIMIZE);
		PumpMessages();
		rig.plugin->IdleEditor();
		ShowWindow(window, SW_RESTORE);
		expect({400, 200});
	}

	HIDDEN_TEST(WindowsEditor, TallWindowSurvivesMinimize) {
		HostRig rig(VST2("TestVST2"));
		ASSERT_TRUE(rig.plugin->OpenEditor({}));
		rig.Do(TestPluginAct::Resize, 1500, 3000.0);
		const HWND window = (HWND)rig.plugin->GetWindow()->GetHandle();
		ShowWindow(window, SW_MINIMIZE);
		PumpMessages();
		ShowWindow(window, SW_RESTORE);
		PumpMessages();
		EXPECT_EQ(rig.plugin->GetWindow()->GetSize(), (std::array<i32, 2>{1500, 3000}));
	}

	HIDDEN_TEST(WindowsLoop, AppHearsAboutLoopsOfPlugins) {
		std::string told;
		const HWND app = (HWND)OpenAppWindow();
		const HWND plugin = (HWND)OpenAppWindow();
		SetWindowSubclass(app, [](HWND window, UINT message, WPARAM wide, LPARAM wider, UINT_PTR, DWORD_PTR text) -> LRESULT {
			if (message == WM_ENTERSIZEMOVE || message == WM_EXITSIZEMOVE)
				*(std::string*)text += message == WM_ENTERSIZEMOVE ? "enter " : "leave ";
			return DefSubclassProc(window, message, wide, wider);
		}, 9, (DWORD_PTR)&told);
		SystemLoop loop;
		loop.Hold(app);
		const auto drag = [](HWND window) {
			NotifyWinEvent(EVENT_SYSTEM_MOVESIZESTART, window, OBJID_WINDOW, CHILDID_SELF);
			PumpMessages();
		};
		drag(app);
		loop.Leave();
		EXPECT_EQ(told, "");
		drag(plugin);
		drag(plugin);
		EXPECT_EQ(told, "enter ");
		loop.Leave();
		loop.Leave();
		EXPECT_EQ(told, "enter leave ");

		const HMENU menu = CreatePopupMenu();
		AppendMenuW(menu, MF_STRING, 1, L"Preset");
		SetTimer(plugin, 1, 50, [](HWND window, UINT, UINT_PTR id, DWORD) {
			KillTimer(window, id);
			EndMenu();
		});
		TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, 0, 0, 0, plugin, nullptr);
		DestroyMenu(menu);
		EXPECT_EQ(told, "enter leave enter ");
		loop.Release();
		drag(plugin);
		EXPECT_EQ(told, "enter leave enter leave ");
		CloseAppWindow(plugin);
		CloseAppWindow(app);
	}

	TEST(WindowsScan, LongPathsDontStopIt) {
		const std::filesystem::path root = std::filesystem::temp_directory_path() / std::format("MSDAWLong{}", GetCurrentProcessId());
		std::vector<std::wstring> folders = {L"\\\\?\\" + root.wstring()};
		for (u32 i = 0; i < 6; ++i)
			folders.push_back(folders.back() + L"\\" + std::wstring(60, L'x'));
		for (const std::wstring& folder : folders)
			ASSERT_TRUE(CreateDirectoryW(folder.c_str(), nullptr));
		std::filesystem::copy_file(kPlugins / VST2("TestVST2"), root / VST2("a"));
		std::filesystem::copy_file(kPlugins / VST2("Synth"), root / VST2("z"));
		PluginScanner::Settings settings;
		settings.folders = {root};
		settings.worker = TextPath(MSDAW_TEST_CONSOLE);
		PluginCatalog catalog;
		PluginScanner scanner;
		scanner.Start(catalog, std::move(settings));
		while (scanner.IsRunning()) {
			scanner.Update(catalog);
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		EXPECT_EQ(catalog.GetPlugins().size(), 2u);
		for (usize i = folders.size(); i-- > 1;)
			RemoveDirectoryW(folders[i].c_str());
		std::filesystem::remove_all(root);
	}

	TEST(WindowsScan, LooksIntoFolderOfUser) {
		EXPECT_TRUE(std::ranges::any_of(GetPluginFolders(), [](const std::string& folder) { return folder.ends_with("\\Programs\\Common\\VST3"); }));
	}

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
