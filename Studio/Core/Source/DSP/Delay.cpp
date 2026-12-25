#include "DSP/Delay.h"

#include <algorithm>
#include <bit>

namespace daw::dsp {
	static constexpr u32 kLongestBlock = 1024;

	DelayLine::DelayLine(u32 channels, u32 maximumDelay) : mMaximum(maximumDelay) {
		const u32 size = std::bit_ceil(maximumDelay + kLongestBlock);
		mMask = size - 1;
		for (u32 channel = 0; channel < channels; ++channel)
			mData[channel].assign(size, 0.0f);
	}

	void DelayLine::Replace(std::shared_ptr<DelayLine> previous) {
		if (previous->mTookOver.load(std::memory_order_acquire))
			previous->mPrevious.reset();
		mPrevious = std::move(previous);
	}

	void DelayLine::TakeOver() {
		if (!mPrevious)
			return;
		if (!mPrevious->mTookOver.load(std::memory_order_relaxed))
			mPrevious->TakeOver();
		const DelayLine& old = *mPrevious;
		mFilled = std::min(old.mFilled, mMaximum);
		for (u32 channel = 0; channel < 2; ++channel) {
			if (mData[channel].empty() || old.mData[channel].empty())
				continue;
			for (u32 back = 1; back <= mFilled; ++back)
				mData[channel][(mWrite - back) & mMask] = old.mData[channel][(old.mWrite - back) & old.mMask];
		}
		mDelay = std::min(old.mDelay, mMaximum);
		mPrimed = old.mPrimed;
	}

	void DelayLine::Process(f32* left, f32* right, u32 frames, u32 delay) {
		if (!mTookOver.load(std::memory_order_relaxed)) {
			TakeOver();
			mTookOver.store(true, std::memory_order_release);
		}
		delay = std::min(delay, mMaximum);
		if (!mPrimed)
			mDelay = delay;
		mPrimed = true;
		if (delay > mFilled)
			delay = mDelay;
		f32* const audio[2] = {left, right};
		for (u32 channel = 0; channel < 2; ++channel) {
			std::vector<f32>& data = mData[channel];
			if (data.empty() || !audio[channel])
				continue;
			for (u32 i = 0; i < frames; ++i)
				data[(mWrite + i) & mMask] = audio[channel][i];
			if (delay == mDelay) {
				for (u32 i = 0; i < frames; ++i)
					audio[channel][i] = data[(mWrite + i - delay) & mMask];
				continue;
			}
			for (u32 i = 0; i < frames; ++i) {
				const f32 before = data[(mWrite + i - mDelay) & mMask];
				const f32 after = data[(mWrite + i - delay) & mMask];
				audio[channel][i] = before + (after - before) * (f32)(i + 1) / (f32)frames;
			}
		}
		mDelay = delay;
		mWrite += frames;
		mFilled = std::min(mFilled + frames, mMaximum);
	}

	void DelayLine::Reset() {
		for (std::vector<f32>& data : mData)
			std::fill(data.begin(), data.end(), 0.0f);
		mFilled = mMaximum;
		mPrimed = false;
		mTookOver.store(true, std::memory_order_release);
	}

	void DelayLine::Forget() {
		mFilled = 0;
		mDelay = 0;
		mPrimed = true;
		mTookOver.store(true, std::memory_order_release);
	}
}
