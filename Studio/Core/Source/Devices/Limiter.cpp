#include "Devices/Limiter.h"

#include "Devices/DeviceParams.h"

#include <bit>

namespace daw {
	static u32 ToFrames(f64 milliseconds, f64 rate) {
		return (u32)std::lround(std::clamp(milliseconds, 0.0, limiter::kMaxLookaheadMs) * 0.001 * rate);
	}

	u32 LimiterProcessor::GetLatency(const Device& device) const {
		return ToFrames(device.values[limiter::Lookahead], GetRate());
	}

	u32 LimiterProcessor::GetWindow() const {
		return ToFrames(GetValues()[limiter::Lookahead], GetRate());
	}

	void LimiterProcessor::PrepareBuffers() {
		const u32 size = std::bit_ceil(ToFrames(limiter::kMaxLookaheadMs, GetRate()) + 2);
		mMask = size - 1;
		for (std::vector<f32>& channel : mDelay)
			channel.assign(size, 0.0f);
		mNeeds.assign(size, {});
		mLowest.assign(size, 1.0f);
	}

	void LimiterProcessor::ResetState() {
		for (std::vector<f32>& channel : mDelay)
			std::fill(channel.begin(), channel.end(), 0.0f);
		std::fill(mLowest.begin(), mLowest.end(), 1.0f);
		mFront = 0;
		mCount = 0;
		mSum = mWindow + 1.0;
		mGain = 1.0f;
	}

	void LimiterProcessor::UpdateValues(bool snap) {
		const f32 gain = (f32)dsp::DbToGain(Get(limiter::Gain));
		if (snap)
			mInputGain.Snap(gain);
		else
			mInputGain.Aim(gain, kControlFrames);
		mReleaseStep = dsp::OnePoleStep(Get(limiter::Release), GetRate());
	}

	void LimiterProcessor::SetWindow(u32 window) {
		if (window == mWindow)
			return;
		mWindow = window;
		mSum = 0.0;
		for (u32 back = 1; back <= window + 1; ++back)
			mSum += mLowest[(mFrame - back) & mMask];
	}

	f32 LimiterProcessor::GetLowest(f32 needed) {
		while (mCount > 0 && mNeeds[mFront & mMask].frame + mWindow < mFrame) {
			++mFront;
			--mCount;
		}
		while (mCount > 0 && mNeeds[(mFront + mCount - 1) & mMask].gain >= needed)
			--mCount;
		mNeeds[(mFront + mCount) & mMask] = {mFrame, needed};
		++mCount;
		return mNeeds[mFront & mMask].gain;
	}

	void LimiterProcessor::Render(ProcessContext& context, u32 begin, u32 end) {
		const f32 ceiling = (f32)dsp::DbToGain(std::min(Get(limiter::Ceiling), 0.0f));
		const u32 delay = std::min(context.latency, mMask);
		SetWindow(std::min(GetWindow(), delay));
		const u32 early = delay - mWindow;
		f32 deepest = 1.0f;
		for (u32 i = begin; i < end; ++i) {
			const f32 gain = mInputGain.Next();
			mDelay[0][mFrame & mMask] = context.left[i] * gain;
			mDelay[1][mFrame & mMask] = context.right[i] * gain;

			const u64 seen = mFrame - early;
			const f32 peak = std::max(std::abs(mDelay[0][seen & mMask]), std::abs(mDelay[1][seen & mMask]));
			const f32 lowest = GetLowest(peak > ceiling ? ceiling / peak : 1.0f);
			mSum += (f64)lowest - mLowest[(mFrame - mWindow - 1) & mMask];
			mLowest[mFrame & mMask] = lowest;
			const f32 target = (f32)(mSum / (mWindow + 1.0));
			mGain = target < mGain ? target : mGain + (target - mGain) * mReleaseStep;
			deepest = std::min(deepest, mGain);

			const u64 played = mFrame - delay;
			context.left[i] = std::clamp(mDelay[0][played & mMask] * mGain, -ceiling, ceiling);
			context.right[i] = std::clamp(mDelay[1][played & mMask] * mGain, -ceiling, ceiling);
			++mFrame;
		}
		mMonitor->Add(deepest);
	}
}
