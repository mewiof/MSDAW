#include "App/SystemLoad.h"

#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <fstream>
#include <string>

namespace daw {
	void SystemLoad::Update(f64 seconds) {
		if (mLooked >= 0.0 && seconds - mLooked < 0.5)
			return;
		mProcessors = (u32)std::max(sysconf(_SC_NPROCESSORS_ONLN), 1l);
		rusage usage = {};
		if (getrusage(RUSAGE_SELF, &usage) == 0) {
			const auto toMicroseconds = [](const timeval& time) { return (u64)time.tv_sec * 1'000'000 + (u64)time.tv_usec; };
			const u64 busy = toMicroseconds(usage.ru_utime) + toMicroseconds(usage.ru_stime);
			if (mLooked >= 0.0)
				mCPU = (f32)std::clamp((f64)(busy - mBusy) * 1e-6 / (seconds - mLooked) / mProcessors, 0.0, 1.0);
			mBusy = busy;
		}
		mLooked = seconds;

		u64 pages = 0;
		if (std::ifstream memory("/proc/self/statm"); memory >> pages >> pages)
			mMemory = pages * (u64)sysconf(_SC_PAGESIZE);
		u64 available = 0;
		std::ifstream system("/proc/meminfo");
		for (std::string line; std::getline(system, line);) {
			const usize colon = std::min(line.find(':'), line.size());
			const u64 bytes = std::strtoull(line.c_str() + std::min(colon + 1, line.size()), nullptr, 10) * 1024;
			if (line.starts_with("MemTotal:"))
				mPhysical = bytes;
			else if (line.starts_with("MemAvailable:"))
				available = bytes;
		}
		if (mPhysical > 0)
			mMemoryLoad = 1.0f - (f32)((f64)available / (f64)mPhysical);
	}
}
