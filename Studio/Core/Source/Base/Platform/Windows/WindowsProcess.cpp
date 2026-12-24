#include "Base/Process.h"

#include "Base/Platform/Windows/WindowsText.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

namespace daw {
	std::vector<std::string> GetProcessArguments() {
		std::vector<std::string> arguments;
		int count = 0;
		wchar_t** words = CommandLineToArgvW(GetCommandLineW(), &count);
		for (int i = 1; words && i < count; ++i)
			arguments.push_back(ToUTF8(std::wstring_view(words[i])));
		LocalFree(words);
		return arguments;
	}

	u32 GetProcessNumber() {
		return GetCurrentProcessId();
	}

	bool IsProcessRunning(u32 number) {
		const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, number);
		if (!process)
			return false;
		const bool running = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
		CloseHandle(process);
		return running;
	}
}
