#pragma once

#include "Base/Queue.h"
#include "Base/Types.h"
#include "DSP/Sinc.h"
#include "Media/Sample.h"

#include <atomic>
#include <memory>

namespace daw {
	class Preview {
	public:
		~Preview();

		void Play(Ref<Sample> sample, f64 rate);
		void Stop();
		void SetLevel(f32 level) { mLevel.store(level, std::memory_order_relaxed); }
		void Collect();
		const Ref<Sample>& GetSample() const { return mSample; }

		void Render(f32* left, f32* right, u32 frames);
	private:
		struct Voice {
			u32 number = 0;
			Ref<Sample> sample;
			std::shared_ptr<const dsp::SincKernel> kernel;
			f64 step = 1.0;
			f64 position = 0.0;
			f32 level = 1.0f;
		};
		struct Slope {
			f32 start = 1.0f;
			f32 step = 0.0f;
		};
		static void Mix(Voice& voice, f32 fade, Slope gain, f32* left, f32* right, u32 frames);
		void Submit(std::unique_ptr<Voice> voice);

		Ref<Sample> mSample;
		u32 mNumber = 0;

		std::atomic<Voice*> mPending{nullptr};
		RingQueue<Voice*, 64> mRetired;
		std::atomic<u32> mEnded{0};
		std::atomic<f32> mLevel{1.0f};

		f32 mGain = 1.0f;
		Voice* mVoice = nullptr;
		Voice* mFading = nullptr;
	};
}
