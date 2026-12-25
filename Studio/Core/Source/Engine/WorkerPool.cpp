#include "Engine/WorkerPool.h"

#include <immintrin.h>

#include <algorithm>
#include <optional>

namespace daw {
	FlushDenormals::FlushDenormals() : mBefore(_mm_getcsr()) {
		_mm_setcsr(mBefore | 0x8040);
	}

	FlushDenormals::~FlushDenormals() {
		_mm_setcsr(mBefore);
	}

	WorkerPool::WorkerPool(u32 threads, Priority priority) {
		for (u32 i = 0; i < threads; ++i)
			mThreads.emplace_back([this, priority] { Loop(priority); });
	}

	WorkerPool::~WorkerPool() {
		mStopping.store(true);
		mWake.Release((u32)mThreads.size());
		for (std::thread& thread : mThreads)
			thread.join();
	}

	void WorkerPool::Loop(Priority priority) {
		std::optional<AudioPriority> audio;
		if (priority == Priority::Audio)
			audio.emplace();
		else
			LowerThreadPriority();
		const FlushDenormals guard;
		for (;;) {
			mWake.Acquire();
			if (mStopping.load())
				return;
			u32 door = mDoor.load(std::memory_order_relaxed);
			while ((door & kOpen) && !mDoor.compare_exchange_weak(door, door + 1, std::memory_order_acquire, std::memory_order_relaxed)) {
			}
			if (!(door & kOpen))
				continue;
			mWork(mContext);
			mDoor.fetch_sub(1, std::memory_order_release);
		}
	}

	void WorkerPool::Run(void (*work)(void* context), void* context, u32 helpers) {
		mWork = work;
		mContext = context;
		mDoor.store(kOpen, std::memory_order_release);
		mWake.Release((u32)std::min<usize>(helpers, mThreads.size()));
		work(context);
		mDoor.fetch_and(~kOpen, std::memory_order_relaxed);
		while (mDoor.load(std::memory_order_acquire) != 0)
			_mm_pause();
	}
}
