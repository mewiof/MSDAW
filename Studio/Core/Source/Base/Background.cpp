#include "Base/Background.h"

#include "Base/Thread.h"

namespace daw {
	Background::Background(u32 threads) {
		for (u32 i = 0; i < threads; ++i)
			mThreads.emplace_back([this] { Work(); });
	}

	Background::~Background() {
		{
			const std::lock_guard lock(mMutex);
			mStopping = true;
			mJobs.clear();
		}
		mWake.notify_all();
		for (std::thread& thread : mThreads)
			thread.join();
	}

	void Background::Run(std::function<void()> job) {
		{
			const std::lock_guard lock(mMutex);
			mJobs.push_back(std::move(job));
		}
		mWake.notify_one();
	}

	void Background::Work() {
		LowerThreadPriority();
		std::unique_lock lock(mMutex);
		while (true) {
			mWake.wait(lock, [this] { return mStopping || !mJobs.empty(); });
			if (mStopping)
				return;
			std::function<void()> job = std::move(mJobs.front());
			mJobs.pop_front();
			++mRunning;
			lock.unlock();
			job();
			// captures die here (not under the lock)
			job = nullptr;
			lock.lock();
			--mRunning;
			mIdle.notify_all();
		}
	}

	void Background::Pump() {
		for (std::function<void()>& finish : mFinished.Take())
			finish();
	}

	void Background::Drain() {
		while (true) {
			{
				std::unique_lock lock(mMutex);
				mIdle.wait(lock, [this] { return mJobs.empty() && mRunning == 0; });
			}
			std::vector<std::function<void()>> finished = mFinished.Take();
			if (finished.empty())
				return;
			for (std::function<void()>& finish : finished)
				finish();
		}
	}
}
