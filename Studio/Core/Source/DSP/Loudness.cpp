#include "DSP/Loudness.h"

#include "DSP/Math.h"

namespace daw::dsp {
	namespace {
		constexpr f64 kAbsoluteGate = -70.0;
		constexpr f64 kIntegratedGate = 10.0;
		constexpr f64 kRangeGate = 20.0;
		constexpr f64 kRangeLow = 0.10;
		constexpr f64 kRangeHigh = 0.95;

		constexpr f64 kBinsPerUnit = 20.0;
		constexpr usize kBins = 2000;
	}

	f32 ToLoudness(f64 power) {
		return power <= 1e-10 ? kNoLoudness : (f32)(-0.691 + 10.0 * std::log10(power));
	}

	void LoudnessMeter::Prepare(f64 sampleRate) {
		const auto design = [&](f64 frequency, f64 q, f64 high, f64 middle) {
			const f64 k = std::tan(kPi * frequency / sampleRate);
			const f64 scale = 1.0 / (1.0 + k / q + k * k);
			return Biquad{(high + middle * k / q + k * k) * scale, 2.0 * (k * k - high) * scale, (high - middle * k / q + k * k) * scale, 2.0 * (k * k - 1.0) * scale, (1.0 - k / q + k * k) * scale};
		};
		const f64 gain = DbToGain(3.999843853973347);
		mShelf = design(1681.9744509555319, 0.7071752369554196, gain, std::pow(gain, 0.4996667741545416));
		mHighPass = design(38.13547087602444, 0.5003270373238773, 1.0, 0.0);
		// not normalized in BS.1770 (normalized reads 0.04 dB low)
		mHighPass.b0 = 1.0;
		mHighPass.b1 = -2.0;
		mHighPass.b2 = 1.0;
		mStepFrames = std::max((u32)std::lround(sampleRate * 0.1), 1u);
		Reset();
	}

	void LoudnessMeter::Reset() {
		mStates = {};
		mFrames = 0;
		mSum = 0.0;
		mPowers = {};
		mSteps = 0;
		mStep = {};
	}

	f64 LoudnessMeter::Average(u32 steps) const {
		if (mSteps < steps)
			return 0.0;
		f64 sum = 0.0;
		for (u32 back = 1; back <= steps; ++back)
			sum += mPowers[(mSteps - back) % kShortTermSteps];
		return sum / steps;
	}

	bool LoudnessMeter::Add(f32 left, f32 right) {
		const f64 weightedLeft = mStates[0][1].Run(mHighPass, mStates[0][0].Run(mShelf, left));
		const f64 weightedRight = mStates[1][1].Run(mHighPass, mStates[1][0].Run(mShelf, right));
		mSum += weightedLeft * weightedLeft + weightedRight * weightedRight;
		if (++mFrames < mStepFrames)
			return false;
		mPowers[mSteps++ % kShortTermSteps] = mSum / mFrames;
		mFrames = 0;
		mSum = 0.0;
		mStep = {(f32)Average(kMomentarySteps), (f32)Average(kShortTermSteps)};
		return true;
	}

	LoudnessHistory::LoudnessHistory() : mMomentary(kBins), mShortTerm(kBins) {}

	void LoudnessHistory::Clear() {
		std::fill(mMomentary.begin(), mMomentary.end(), Bin());
		std::fill(mShortTerm.begin(), mShortTerm.end(), Bin());
	}

	void LoudnessHistory::Add(const LoudnessStep& step) {
		const auto add = [](Histogram& histogram, f32 power) {
			const f64 loudness = ToLoudness(power);
			if (loudness <= kAbsoluteGate)
				return;
			Bin& bin = histogram[std::min((usize)((loudness - kAbsoluteGate) * kBinsPerUnit), kBins - 1)];
			++bin.count;
			bin.power += power;
		};
		add(mMomentary, step.momentary);
		add(mShortTerm, step.shortTerm);
	}

	f64 LoudnessHistory::GetGate(const Histogram& histogram, f64 below) {
		u64 count = 0;
		f64 power = 0.0;
		for (const Bin& bin : histogram) {
			count += bin.count;
			power += bin.power;
		}
		return count == 0 ? kNoLoudness : ToLoudness(power / count) - below;
	}

	static usize FirstBin(f64 gate) {
		return (usize)std::clamp((gate - kAbsoluteGate) * kBinsPerUnit, 0.0, (f64)kBins);
	}

	f32 LoudnessHistory::GetIntegrated() const {
		u64 count = 0;
		f64 power = 0.0;
		for (usize i = FirstBin(GetGate(mMomentary, kIntegratedGate)); i < kBins; ++i) {
			count += mMomentary[i].count;
			power += mMomentary[i].power;
		}
		return count == 0 ? kNoLoudness : ToLoudness(power / count);
	}

	f32 LoudnessHistory::GetRange() const {
		const usize first = FirstBin(GetGate(mShortTerm, kRangeGate));
		u64 total = 0;
		for (usize i = first; i < kBins; ++i)
			total += mShortTerm[i].count;
		if (total < 2)
			return 0.0f;
		const auto percentile = [&](f64 share) {
			const u64 wanted = (u64)std::llround(share * (total - 1));
			u64 passed = 0;
			for (usize i = first; i < kBins; ++i) {
				passed += mShortTerm[i].count;
				if (passed > wanted)
					return (f64)i / kBinsPerUnit;
			}
			return 0.0;
		};
		return (f32)(percentile(kRangeHigh) - percentile(kRangeLow));
	}

	TruePeakMeter::TruePeakMeter() {
		constexpr u32 kTotal = kPhases * kTaps;
		for (u32 phase = 0; phase < kPhases; ++phase) {
			f64 sum = 0.0;
			std::array<f64, kTaps> taps;
			for (u32 tap = 0; tap < kTaps; ++tap) {
				const u32 index = phase + tap * kPhases;
				const f64 x = ((f64)index - (kTotal - 1) * 0.5) / kPhases;
				const f64 angle = kTau * index / (kTotal - 1);
				taps[tap] = std::sin(kPi * x) / (kPi * x) * (0.42 - 0.5 * std::cos(angle) + 0.08 * std::cos(2.0 * angle));
				sum += taps[tap];
			}
			for (u32 tap = 0; tap < kTaps; ++tap)
				mKernel[phase][kTaps - 1 - tap] = (f32)(taps[tap] / sum);
		}
	}

	f32 TruePeakMeter::Measure(const f32* samples, u32 frames, bool quiet) {
		constexpr u32 kPiece = 256;
		f32 peak = 0.0f;
		for (u32 at = 0; at < frames; at += kPiece) {
			const u32 count = std::min(frames - at, kPiece);
			std::array<f32, kTaps + kPiece> line;
			std::copy(mTail.begin(), mTail.end(), line.begin());
			std::copy_n(samples + at, count, line.begin() + kTaps);
			if (!quiet) {
				for (u32 i = 1; i <= count; ++i) {
					for (const std::array<f32, kTaps>& kernel : mKernel) {
						f32 sum = 0.0f;
						for (u32 tap = 0; tap < kTaps; ++tap)
							sum += kernel[tap] * line[i + tap];
						peak = std::max(peak, std::abs(sum));
					}
				}
			}
			std::copy_n(line.begin() + count, kTaps, mTail.begin());
		}
		return peak;
	}
}
