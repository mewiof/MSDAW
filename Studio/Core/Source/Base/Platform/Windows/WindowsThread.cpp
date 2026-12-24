#include "Base/Thread.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <avrt.h>

namespace daw {
	void LowerThreadPriority() {
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	}

	AudioPriority::AudioPriority() {
		DWORD index = 0;
		mHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &index);
	}

	AudioPriority::~AudioPriority() {
		if (mHandle)
			AvRevertMmThreadCharacteristics(mHandle);
	}

	Semaphore::Semaphore() : mHandle(CreateSemaphoreW(nullptr, 0, 1 << 20, nullptr)) {}

	Semaphore::~Semaphore() {
		CloseHandle(mHandle);
	}

	void Semaphore::Release(u32 count) {
		ReleaseSemaphore(mHandle, (LONG)count, nullptr);
	}

	void Semaphore::Acquire() {
		WaitForSingleObject(mHandle, INFINITE);
	}
}
