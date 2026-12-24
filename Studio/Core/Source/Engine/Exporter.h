#pragma once

#include "Base/Status.h"
#include "Base/Types.h"
#include "DSP/Loudness.h"
#include "Engine/Renderer.h"
#include "Media/WaveWriter.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

namespace daw {
	class Exporter {
	public:
		struct Settings {
			std::filesystem::path path;
			WaveFormat format = WaveFormat::PCM24;
			bool dither = true;
			f64 start = 0.0;
			f64 end = 0.0;
			f64 tail = 0.0;
			f64 sampleRate = 0.0;
		};

		Exporter(Renderer& renderer, std::unique_ptr<RenderPlan> plan, Settings settings);
		~Exporter();
		Exporter(const Exporter&) = delete;
		Exporter& operator=(const Exporter&) = delete;

		Status Run();
		void Start();

		void Cancel() { mCanceled.store(true, std::memory_order_relaxed); }
		f32 GetProgress() const { return mProgress.load(std::memory_order_relaxed); }
		bool IsDone() const { return mDone.load(std::memory_order_acquire); }
		void Wait(std::chrono::milliseconds longest);

		const Status& GetResult() const { return mResult; }
		f32 GetPeak() const { return mPeak; }
		f32 GetLoudness() const { return mLoudness; }
		f64 GetSeconds() const { return mSeconds; }
		const Settings& GetSettings() const { return mSettings; }
	private:
		Status Render();
		void Settle(u32 latency, f64 rate);

		Renderer& mRenderer;
		std::unique_ptr<RenderPlan> mPlan;
		Settings mSettings;
		Status mResult;
		f32 mPeak = 0.0f;
		f32 mLoudness = dsp::kNoLoudness;
		f64 mSeconds = 0.0;
		std::atomic<f32> mProgress{0.0f};
		std::atomic<bool> mCanceled{false};
		std::atomic<bool> mDone{false};
		std::mutex mMutex;
		std::condition_variable mFinished;
		std::thread mThread;
	};
}
