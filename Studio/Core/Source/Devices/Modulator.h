#pragma once

#include "Base/Types.h"
#include "Devices/DeviceParams.h"
#include "Model/Device.h"

#include <span>

namespace daw {
	namespace modulator {
		f64 GetShape(u32 shape, f64 phase);
		f64 GetStepCurve(u32 curve, f64 position);
		f64 GetRandom(u64 seed, i64 step);

		f64 GetLane(std::span<const f64> values, const ::daw::Modulator& pattern, u32 lane, f64 cycle, u64 draw = 0);
		f64 GetSpeed(std::span<const f64> values, f64 bpm);
	}

	class ModulatorVoice {
	public:
		struct Moment {
			bool playing = false;
			bool jumped = false;
			bool note = false;
			f64 noteBeat = 0.0;
			f64 beat = 0.0;
			f64 bpm = 120.0;
			f64 seconds = 0.0;
		};

		f64 Evaluate(std::span<const f64> values, const Modulator& pattern, const Moment& moment);
		f64 GetPhase() const { return mPhase; }
		void Reset();
	private:
		void Trigger(f64 beat);
		f64 GetEnvelope(std::span<const f64> values) const;

		u64 mTriggers = 0;
		f64 mAnchor = 0.0;
		bool mStarted = false;
		f64 mFree = 0.0;
		f64 mEnvelope = -1.0;
		f64 mValue = 0.0;
		bool mSnap = true;
		f64 mPhase = 0.0;
	};
}
