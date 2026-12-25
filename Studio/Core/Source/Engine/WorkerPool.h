#pragma once

#include "Base/Thread.h"
#include "Base/Types.h"

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

namespace daw {
	class WorkerPool {
	public:
		enum class Priority : u8 {
			Audio,
			Low
		};

		explicit WorkerPool(u32 threads, Priority priority = Priority::Audio);
		~WorkerPool();
		WorkerPool(const WorkerPool&) = delete;
		WorkerPool& operator=(const WorkerPool&) = delete;

		void Run(void (*work)(void* context), void* context, u32 helpers);
		u32 GetThreadCount() const { return (u32)mThreads.size(); }
	private:
		void Loop(Priority priority);

		static constexpr u32 kOpen = 1u << 31;

		std::atomic<u32> mDoor{0};
		void (*mWork)(void* context) = nullptr;
		void* mContext = nullptr;
		std::atomic<bool> mStopping{false};
		Semaphore mWake;
		std::vector<std::thread> mThreads;
	};

	class FlushDenormals {
	public:
		FlushDenormals();
		~FlushDenormals();
		FlushDenormals(const FlushDenormals&) = delete;
		FlushDenormals& operator=(const FlushDenormals&) = delete;
	private:
		u32 mBefore;
	};
}
