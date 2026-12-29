#include "Desk.h"

#include "Base/Platform/Windows/WindowsText.h"
#include "Host/EditorWindow.h"

#include <gtest/gtest.h>

#include <cstring>
#include <format>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace daw::test {
	void RunHidden(const std::function<void()>& body) {
		const HDESK desktop = CreateDesktopW(L"MSDAWCoreTests", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
		ASSERT_NE(desktop, nullptr);
		std::thread([&] {
			if (SetThreadDesktop(desktop))
				body();
			else
				ADD_FAILURE();
		}).join();
		CloseDesktop(desktop);
	}

	void PumpMessages() {
		EditorWindow::Pump();
	}

	void* OpenAppWindow() {
		return CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	}

	void* GetDisplay() {
		return nullptr;
	}

	void CloseAppWindow(void* window) {
		DestroyWindow((HWND)window);
	}

	void AskToClose(void* window) {
		PostMessageW((HWND)window, WM_CLOSE, 0, 0);
	}

	void FocusWindow(void* window) {
		SetActiveWindow((HWND)window);
		SetFocus((HWND)window);
	}

	void HoldSpace(void* window) {
		SendMessageW((HWND)window, WM_KEYDOWN, VK_SPACE, 0);
	}

	void PressSpace(void* window) {
		HoldSpace(window);
		SendMessageW((HWND)window, WM_KEYDOWN, VK_SPACE, 1 << 30);
		SendMessageW((HWND)window, WM_KEYUP, VK_SPACE, 0);
	}

	void DragBottom(void* window, i32 pixels) {
		const HWND handle = (HWND)window;
		RECT rect = {};
		GetWindowRect(handle, &rect);
		rect.bottom += pixels;
		SendMessageW(handle, WM_SIZING, WMSZ_BOTTOM, (LPARAM)&rect);
		SetWindowPos(handle, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	}

	bool IsResizable(void* window) {
		return (GetWindowLongPtrW((HWND)window, GWL_STYLE) & WS_THICKFRAME) != 0;
	}

	bool TakesFiles(void* window) {
		return (GetWindowLongPtrW((HWND)window, GWL_EXSTYLE) & WS_EX_ACCEPTFILES) != 0;
	}

	std::string GetWindowTitle(void* window) {
		wchar_t title[64] = {};
		GetWindowTextW((HWND)window, title, 64);
		return ToUTF8(std::wstring_view(title));
	}

	std::string RunProgram(const std::string& program, const std::vector<std::string>& arguments, const std::string& input, u32& code) {
		std::wstring command = std::format(L"\"{}\"", ToWide(program));
		for (const std::string& argument : arguments)
			command += std::format(L" \"{}\"", ToWide(argument));
		SECURITY_ATTRIBUTES inherited = {sizeof(inherited), nullptr, TRUE};
		HANDLE theirs[2] = {};
		HANDLE ours[2] = {};
		CreatePipe(&theirs[0], &ours[0], &inherited, 1 << 20);
		CreatePipe(&ours[1], &theirs[1], &inherited, 1 << 20);
		for (const HANDLE handle : ours)
			SetHandleInformation(handle, HANDLE_FLAG_INHERIT, 0);
		const HANDLE nowhere = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0, nullptr);
		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = theirs[0];
		startup.hStdOutput = theirs[1];
		startup.hStdError = nowhere;
		PROCESS_INFORMATION process = {};
		const bool started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
		CloseHandle(theirs[0]);
		CloseHandle(theirs[1]);
		CloseHandle(nowhere);
		EXPECT_TRUE(started);
		DWORD count = 0;
		WriteFile(ours[0], input.data(), (DWORD)input.size(), &count, nullptr);
		CloseHandle(ours[0]);
		std::string output;
		for (char buffer[4096]; ReadFile(ours[1], buffer, sizeof(buffer), &count, nullptr) && count > 0;)
			output.append(buffer, count);
		CloseHandle(ours[1]);
		WaitForSingleObject(process.hProcess, 20000);
		DWORD ended = 0;
		GetExitCodeProcess(process.hProcess, &ended);
		code = ended;
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
		std::erase(output, '\r');
		return output;
	}

	void LinkFolder(const std::filesystem::path& link, const std::filesystem::path& target) {
		// symbolic links need extra rights
		EXPECT_EQ(_wsystem(std::format(L"mklink /J \"{}\" \"{}\" > NUL", link.wstring(), target.wstring()).c_str()), 0);
	}

	void SetReadable(const std::filesystem::path& folder, bool readable) {
		EXPECT_EQ(_wsystem(std::format(L"icacls \"{}\" {} > NUL", folder.wstring(), readable ? L"/remove:d *S-1-1-0" : L"/deny *S-1-1-0:(RD)").c_str()), 0);
	}

	std::filesystem::path GetSystemLibrary() {
		wchar_t system[MAX_PATH] = {};
		GetSystemDirectoryW(system, MAX_PATH);
		return std::filesystem::path(system) / "version.dll";
	}

	bool IsLibraryLoaded(const std::filesystem::path& path) {
		return GetModuleHandleW(path.c_str()) != nullptr;
	}

	usize MakeForeign(std::string& library) {
		u32 header = 0;
		std::memcpy(&header, library.data() + 0x3C, sizeof(header));
		const u16 machine = IMAGE_FILE_MACHINE_I386;
		const u16 magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
		std::memcpy(library.data() + header + 4, &machine, sizeof(machine));
		std::memcpy(library.data() + header + 24, &magic, sizeof(magic));
		std::memmove(library.data() + header + 24 + 92, library.data() + header + 24 + 108, 4 + 16 * 8);
		return header + 10;
	}
}
