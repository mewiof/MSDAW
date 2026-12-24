#pragma once

#include "Base/Types.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace daw::dsp {
	inline constexpr f64 kPi = std::numbers::pi;
	inline constexpr f64 kTau = 2.0 * std::numbers::pi;

	inline f64 DbToGain(f64 db) {
		return std::exp(db * (std::numbers::ln10 / 20.0));
	}

	inline f64 GainToDb(f64 gain) {
		return 20.0 * std::log10(std::max(gain, 1e-9));
	}

	inline f32 FaderGain(f64 db, f64 minimumDb) {
		return db <= minimumDb ? 0.0f : (f32)DbToGain(db);
	}

	inline f32 OnePoleStep(f64 milliseconds, f64 stepsPerSecond) {
		return milliseconds <= 0.0 ? 1.0f : (f32)-std::expm1(-1000.0 / (milliseconds * stepsPerSecond));
	}

	inline f64 Lerp(f64 from, f64 to, f64 position) {
		return from + (to - from) * position;
	}

	inline f64 Wrap(f64 phase) {
		return phase - std::floor(phase);
	}

	class Random {
	public:
		explicit Random(u32 seed = 0x9E3779B9) : mState(seed | 1) {}

		f32 Next() {
			mState ^= mState << 13;
			mState ^= mState >> 17;
			mState ^= mState << 5;
			return (f32)(mState >> 8) / 16777216.0f;
		}
	private:
		u32 mState;
	};

	class Ramp {
	public:
		void Snap(f32 value) {
			mValue = value;
			mTarget = value;
			mLeft = 0;
		}

		void Aim(f32 target, u32 frames) {
			if (target == mTarget)
				return;
			mTarget = target;
			mLeft = std::max(frames, 1u);
			mStep = (target - mValue) / (f32)mLeft;
		}

		f32 Next() {
			if (mLeft == 0)
				return mTarget;
			mValue = --mLeft == 0 ? mTarget : mValue + mStep;
			return mValue;
		}

		f32 GetValue() const { return mLeft == 0 ? mTarget : mValue; }
		f32 GetTarget() const { return mTarget; }
		bool IsMoving() const { return mLeft > 0; }
	private:
		f32 mValue = 0.0f;
		f32 mTarget = 0.0f;
		f32 mStep = 0.0f;
		u32 mLeft = 0;
	};
}
