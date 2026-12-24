#pragma once

#include "Base/Types.h"

namespace daw {
	void LowerThreadPriority();

	class AudioPriority {
	public:
		AudioPriority();
		~AudioPriority();
		AudioPriority(const AudioPriority&) = delete;
		AudioPriority& operator=(const AudioPriority&) = delete;
	private:
		void* mHandle = nullptr;
	};

	class Semaphore {
	public:
		Semaphore();
		~Semaphore();
		Semaphore(const Semaphore&) = delete;
		Semaphore& operator=(const Semaphore&) = delete;

		void Release(u32 count);
		void Acquire();
	private:
		void* mHandle;
	};
}
