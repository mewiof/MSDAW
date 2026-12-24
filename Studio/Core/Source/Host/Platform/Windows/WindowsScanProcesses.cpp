#include "Host/ScanProcesses.h"

#include "Base/Platform/Windows/WindowsText.h"

#include <format>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace daw {
	static constexpr wchar_t kDesktopName[] = L"MSDAWScan";
	static_assert(ScanProcesses::kMost == MAXIMUM_WAIT_OBJECTS);

	struct ScanProcesses::State {
		HDESK desktop = CreateDesktopW(kDesktopName, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
		HANDLE job = CreateJobObjectW(nullptr, nullptr);
	};

	ScanProcesses::ScanProcesses() : mState(new State()) {
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
		SetInformationJobObject(mState->job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
	}

	ScanProcesses::~ScanProcesses() {
		CloseHandle(mState->job);
		if (mState->desktop)
			CloseDesktop(mState->desktop);
	}

	std::optional<ScanProcesses::ID> ScanProcesses::Start(const std::filesystem::path& program, const std::vector<std::string>& arguments, std::string& error) {
		std::wstring command = std::format(L"\"{}\"", program.wstring());
		for (const std::string& argument : arguments)
			command += std::format(L" \"{}\"", ToWide(argument));
		std::wstring desktop = kDesktopName;
		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		startup.lpDesktop = desktop.data();
		PROCESS_INFORMATION process = {};
		if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &startup, &process)) {
			error = std::format("error {}", GetLastError());
			return std::nullopt;
		}
		AssignProcessToJobObject(mState->job, process.hProcess);
		ResumeThread(process.hThread);
		CloseHandle(process.hThread);
		return (ID)process.hProcess;
	}

	void ScanProcesses::Wait(std::span<const ID> processes) {
		WaitForMultipleObjects((DWORD)processes.size(), (const HANDLE*)processes.data(), FALSE, 50);
	}

	std::optional<u32> ScanProcesses::TakeExitCode(ID process) {
		if (WaitForSingleObject((HANDLE)process, 0) != WAIT_OBJECT_0)
			return std::nullopt;
		DWORD code = 0;
		GetExitCodeProcess((HANDLE)process, &code);
		CloseHandle((HANDLE)process);
		return (u32)code;
	}

	void ScanProcesses::End(ID process) {
		TerminateProcess((HANDLE)process, 1);
		WaitForSingleObject((HANDLE)process, 5000);
		CloseHandle((HANDLE)process);
	}

	std::string ScanProcesses::DescribeCrash(u32 code) {
		return std::format("{:X}", code);
	}

	void ScanProcesses::FollowParent() {}
}
