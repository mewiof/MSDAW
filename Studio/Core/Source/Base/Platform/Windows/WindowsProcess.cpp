#include "Base/Process.h"

#include "Base/Platform/Windows/WindowsText.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <cwchar>

namespace daw {
	namespace {
		class RunningProcess {
		public:
			explicit RunningProcess(u32 number) : mProcess(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, number)) {}
			~RunningProcess() {
				if (mProcess)
					CloseHandle(mProcess);
			}
			RunningProcess(const RunningProcess&) = delete;
			RunningProcess& operator=(const RunningProcess&) = delete;

			explicit operator bool() const { return mProcess && WaitForSingleObject(mProcess, 0) == WAIT_TIMEOUT; }

			std::wstring GetProgram() const {
				std::wstring path(32768, L'\0');
				DWORD size = (DWORD)path.size();
				if (!QueryFullProcessImageNameW(mProcess, 0, path.data(), &size))
					return {};
				path.resize(size);
				return path.substr(path.find_last_of(L'\\') + 1);
			}

			u64 GetStart() const {
				FILETIME start{};
				FILETIME ignored{};
				GetProcessTimes(mProcess, &start, &ignored, &ignored, &ignored);
				return (u64)start.dwHighDateTime << 32 | start.dwLowDateTime;
			}
		private:
			HANDLE mProcess;
		};
	}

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
		const RunningProcess process(number);
		return process && _wcsicmp(process.GetProgram().c_str(), RunningProcess(GetProcessNumber()).GetProgram().c_str()) == 0;
	}

	u64 GetProcessStart(u32 number) {
		const RunningProcess process(number);
		return process ? process.GetStart() : 0;
	}
}
