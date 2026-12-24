#include "Base/Process.h"
#include "Console/Console.h"
#include "Engine/WorkerPool.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <ole2.h>

namespace {
	constexpr UINT kCrashed = 3;

	void EndOnAbort(int) {
		TerminateProcess(GetCurrentProcess(), kCrashed);
	}

	LONG WINAPI EndOnException(EXCEPTION_POINTERS*) {
		TerminateProcess(GetCurrentProcess(), kCrashed);
		return EXCEPTION_EXECUTE_HANDLER;
	}

	void SilenceCrashes() {
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
		SetUnhandledExceptionFilter(EndOnException);
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
		std::signal(SIGABRT, EndOnAbort);
	}
}

int main() {
	SilenceCrashes();
	SetConsoleOutputCP(CP_UTF8);
	const daw::FlushDenormals guard;
	(void)OleInitialize(nullptr);

	const int code = daw::console::Run(daw::GetProcessArguments());
	std::fflush(stdout);
	std::fflush(stderr);
	TerminateProcess(GetCurrentProcess(), (UINT)code);
	return code;
}
