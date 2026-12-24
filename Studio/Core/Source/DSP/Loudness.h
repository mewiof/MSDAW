#pragma once

#include "Base/Types.h"
#include "DSP/Biquad.h"

#include <array>
#include <vector>

namespace daw::dsp {
	inline constexpr f32 kNoLoudness = -100.0f;

	f32 ToLoudness(f64 power);

	struct LoudnessStep {
		f32 momentary = 0.0f;
		f32 shortTerm = 0.0f;
	};

	class LoudnessMeter {
	public:
		void Prepare(f64 sampleRate);
		void Reset();

		bool Add(f32 left, f32 right);
		const LoudnessStep& GetStep() const { return mStep; }
	private:
		static constexpr u32 kMomentarySteps = 4;
		static constexpr u32 kShortTermSteps = 30;

		f64 Average(u32 steps) const;

		Biquad mShelf;
		Biquad mHighPass;
		std::array<std::array<BiquadState, 2>, 2> mStates{};
		u32 mStepFrames = 4800;
		u32 mFrames = 0;
		f64 mSum = 0.0;
		std::array<f64, kShortTermSteps> mPowers{};
		u32 mSteps = 0;
		LoudnessStep mStep;
	};

	class LoudnessHistory {
	public:
		LoudnessHistory();
		void Add(const LoudnessStep& step);
		void Clear();

		f32 GetIntegrated() const;
		f32 GetRange() const;
	private:
		struct Bin {
			u32 count = 0;
			f64 power = 0.0;
		};
		using Histogram = std::vector<Bin>;

		static f64 GetGate(const Histogram& histogram, f64 below);

		Histogram mMomentary;
		Histogram mShortTerm;
	};

	class TruePeakMeter {
	public:
		TruePeakMeter();
		void Reset() { mTail.fill(0.0f); }
		f32 Measure(const f32* samples, u32 frames, bool quiet);
	private:
		static constexpr u32 kPhases = 4;
		static constexpr u32 kTaps = 12;

		std::array<std::array<f32, kTaps>, kPhases> mKernel;
		std::array<f32, kTaps> mTail{};
	};
}
