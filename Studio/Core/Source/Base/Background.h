#pragma once

#include "Base/Queue.h"
#include "Base/Types.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace daw {
	class Background {
	public:
		explicit Background(u32 threads = 2);
		~Background();
		Background(const Background&) = delete;
		Background& operator=(const Background&) = delete;

		void Run(std::function<void()> job);

		template <typename Job, typename Finish>
		void Run(Job job, Finish finish) {
			Run([this, job = std::move(job), finish = std::move(finish)] {
				auto result = std::make_shared<decltype(job())>(job());
				mFinished.Post([result, finish] { finish(std::move(*result)); });
			});
		}

		void Pump();
		void Drain();
	private:
		void Work();

		std::mutex mMutex;
		std::condition_variable mWake;
		std::condition_variable mIdle;
		std::deque<std::function<void()>> mJobs;
		u32 mRunning = 0;
		bool mStopping = false;
		Mailbox<std::function<void()>> mFinished;
		std::vector<std::thread> mThreads;
	};
}
