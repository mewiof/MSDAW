#include "App/SystemLoad.h"

#include <windows.h>

#include <psapi.h>

#include <algorithm>

namespace daw {
	namespace {
		u64 ToTicks(const FILETIME& time) {
			return (u64)time.dwHighDateTime << 32 | time.dwLowDateTime;
		}
	}

	void SystemLoad::Update(f64 seconds) {
		if (mLooked >= 0.0 && seconds - mLooked < 0.5)
			return;
		SYSTEM_INFO system;
		GetSystemInfo(&system);
		mProcessors = std::max<u32>(system.dwNumberOfProcessors, 1);

		FILETIME created, ended, kernel, user;
		if (GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user)) {
			const u64 busy = ToTicks(kernel) + ToTicks(user);
			if (mLooked >= 0.0)
				mCPU = (f32)std::clamp((f64)(busy - mBusy) * 1e-7 / (seconds - mLooked) / mProcessors, 0.0, 1.0);
			mBusy = busy;
		}
		mLooked = seconds;

		PROCESS_MEMORY_COUNTERS counters;
		if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
			mMemory = counters.WorkingSetSize;
		MEMORYSTATUSEX memory;
		memory.dwLength = sizeof(memory);
		if (GlobalMemoryStatusEx(&memory)) {
			mPhysical = memory.ullTotalPhys;
			mMemoryLoad = (f32)memory.dwMemoryLoad / 100.0f;
		}
	}
}
