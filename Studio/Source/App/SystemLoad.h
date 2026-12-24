#pragma once

#include "Base/Types.h"

namespace daw {
	class SystemLoad {
	public:
		void Update(f64 seconds);

		f32 GetCPU() const { return mCPU; }
		u32 GetProcessors() const { return mProcessors; }
		u64 GetMemory() const { return mMemory; }
		u64 GetPhysicalMemory() const { return mPhysical; }
		f32 GetMemoryLoad() const { return mMemoryLoad; }
	private:
		f64 mLooked = -1.0;
		u64 mBusy = 0;
		f32 mCPU = 0.0f;
		u32 mProcessors = 1;
		u64 mMemory = 0;
		u64 mPhysical = 0;
		f32 mMemoryLoad = 0.0f;
	};
}
