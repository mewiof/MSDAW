#include "Devices/BitCrusher.h"

#include "DSP/Math.h"
#include "Devices/DeviceParams.h"

namespace daw {
	void BitCrusherProcessor::ResetState() {
		mPhase = 0.0f;
		mHeld[0] = 0.0f;
		mHeld[1] = 0.0f;
	}

	void BitCrusherProcessor::Render(ProcessContext& context, u32 begin, u32 end) {
		const f32 interval = Get(bitcrusher::Downsample);
		const f32 drive = (f32)dsp::DbToGain(Get(bitcrusher::Drive));
		const f32 steps = std::exp2(Get(bitcrusher::Bits) - 1.0f);
		const auto crush = [&](f32 input) { return std::max(std::floor(std::clamp(input * drive, -1.0f, 1.0f) * steps) / steps, -1.0f); };
		for (u32 i = begin; i < end; ++i) {
			mPhase += 1.0f;
			if (mPhase >= interval) {
				mPhase -= interval;
				mHeld[0] = crush(context.left[i]);
				mHeld[1] = crush(context.right[i]);
			}
			context.left[i] = mHeld[0];
			context.right[i] = mHeld[1];
		}
	}
}
