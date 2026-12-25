#pragma once

#include "Base/Types.h"

#include <atomic>
#include <memory>
#include <vector>

namespace daw::dsp {
	class DelayLine {
	public:
		DelayLine(u32 channels, u32 maximumDelay);

		void Replace(std::shared_ptr<DelayLine> previous);

		void Process(f32* left, f32* right, u32 frames, u32 delay);
		void Reset();
		void Forget();

		u32 GetMaximumDelay() const { return mMaximum; }
	private:
		void TakeOver();

		u32 mMaximum;
		u32 mMask;
		std::vector<f32> mData[2];
		u32 mWrite = 0;
		u32 mFilled = 0;
		u32 mDelay = 0;
		bool mPrimed = true;
		std::shared_ptr<DelayLine> mPrevious;
		std::atomic<bool> mTookOver{false};
	};
}
