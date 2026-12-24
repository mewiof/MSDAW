#include "DSP/Halfband.h"

#include "DSP/Math.h"

namespace daw::dsp {
	Halfband::Halfband() {
		constexpr f64 kCenter = 15.0;
		f64 sum = 0.0;
		for (u32 i = 0; i < kTaps / 2; ++i) {
			const f64 index = i * 2.0;
			const f64 offset = index - kCenter;
			const f64 phase = kTau * index / (kCenter * 2.0);
			mKernel[i] = std::sin(kPi * offset * 0.5) / (kPi * offset) * (0.42 - 0.5 * std::cos(phase) + 0.08 * std::cos(2.0 * phase));
			sum += mKernel[i] * 2.0;
		}
		for (f64& tap : mKernel)
			tap *= 0.5 / sum;
	}

	void Halfband::Reset() {
		mFiltered.fill(0.0);
		mDelayed.fill(0.0);
	}

	f64 Halfband::Filter() const {
		f64 sum = 0.0;
		for (u32 i = 0; i < kTaps / 2; ++i)
			sum += mKernel[i] * (mFiltered[(mWrite - i) & kMask] + mFiltered[(mWrite - (kTaps - 1 - i)) & kMask]);
		return sum;
	}

	void Halfband::Up(f64 input, f64& first, f64& second) {
		mFiltered[mWrite & kMask] = input;
		first = Filter() * 2.0;
		second = mFiltered[(mWrite - 7) & kMask];
		++mWrite;
	}

	f64 Halfband::Down(f64 first, f64 second) {
		mFiltered[mWrite & kMask] = first;
		mDelayed[mWrite & kMask] = second;
		const f64 output = Filter() + 0.5 * mDelayed[(mWrite - 8) & kMask];
		++mWrite;
		return output;
	}
}
