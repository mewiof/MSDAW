#include "Devices/Modulator.h"

#include "DSP/Math.h"

namespace daw {
	namespace modulator {
		f64 GetShape(u32 shape, f64 phase) {
			switch (shape) {
			case Sine:
				return 0.5 - 0.5 * std::cos(dsp::kTau * phase);
			case Triangle:
				return phase < 0.5 ? phase * 2.0 : 2.0 - phase * 2.0;
			case SawDown:
				return 1.0 - phase;
			case SawUp:
				return phase;
			case Square:
				return phase < 0.5 ? 1.0 : 0.0;
			default:
				return 0.0;
			}
		}

		f64 GetStepCurve(u32 curve, f64 t) {
			const f64 stair = std::min(std::floor(t * 4.0), 3.0) / 3.0;
			switch (curve) {
			case Hold:
				return 1.0;
			case RampUp:
				return t;
			case RampDown:
				return 1.0 - t;
			case ExpRise:
				return t * t;
			case ExpFall:
				return (1.0 - t) * (1.0 - t);
			case CurveTriangle:
				return t < 0.5 ? t * 2.0 : 2.0 - t * 2.0;
			case Hump:
				return std::sin(dsp::kPi * t);
			case Pulse:
				return t < 0.5 ? 1.0 : 0.0;
			case Double:
				return t < 0.25 || (t >= 0.5 && t < 0.75) ? 1.0 : 0.0;
			case StairUp:
				return stair;
			case StairDown:
				return 1.0 - stair;
			default:
				return 0.0;
			}
		}

		f64 GetRandom(u64 seed, i64 step) {
			u64 x = seed * 0x9E3779B97F4A7C15 + (u64)step;
			x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9;
			x = (x ^ (x >> 27)) * 0x94D049BB133111EB;
			return (f64)((x ^ (x >> 31)) >> 11) / 9007199254740992.0;
		}

		f64 GetLane(std::span<const f64> values, const ::daw::Modulator& pattern, u32 lane, f64 cycle, u64 draw) {
			const u32 steps = std::clamp((u32)std::lround(values[Steps]), 1u, kModulatorSteps);
			const f64 phase = dsp::Wrap(cycle);
			const u32 step = std::min((u32)(phase * steps), steps - 1);
			const ModulatorLane& shape = pattern.lanes[lane];
			switch (std::lround(values[Mode])) {
			case Performer:
				return GetStepCurve(shape.curves[step], phase * steps - step) * shape.heights[step];
			case Stepper:
				return shape.levels[step];
			default:
				break;
			}
			const u32 kind = (u32)std::lround(values[lane == 0 ? ShapeA : ShapeB]);
			if (kind == Random)
				return GetRandom((pattern.seed + draw * 7919) * 2 + lane, (i64)std::floor(cycle) * steps + step);
			return GetShape(kind, phase);
		}

		f64 GetSpeed(std::span<const f64> values, f64 bpm) {
			if (values[Sync] < 0.5)
				return values[Rate];
			const usize division = std::min((usize)std::lround(values[Division]), kDivisionBeats.size() - 1);
			return bpm / 60.0 / kDivisionBeats[division];
		}
	}

	void ModulatorVoice::Reset() {
		mTriggers = 0;
		mStarted = false;
		mFree = 0.0;
		mEnvelope = -1.0;
		mSnap = true;
	}

	void ModulatorVoice::Trigger(f64 beat) {
		mAnchor = beat;
		mFree = 0.0;
		mEnvelope = 0.0;
		++mTriggers;
	}

	f64 ModulatorVoice::GetEnvelope(std::span<const f64> values) const {
		if (mEnvelope < 0.0)
			return 0.0;
		const f64 attack = values[modulator::Attack] * 0.001;
		if (mEnvelope < attack)
			return mEnvelope / attack;
		const f64 left = 1.0 - (mEnvelope - attack) / std::max(values[modulator::Decay] * 0.001, 1e-6);
		return left > 0.0 ? left * left : 0.0;
	}

	f64 ModulatorVoice::Evaluate(std::span<const f64> values, const Modulator& pattern, const Moment& moment) {
		const bool restarts = values[modulator::Restart] > 0.5;
		const f64 speed = modulator::GetSpeed(values, moment.bpm);
		mFree += moment.seconds * speed;
		if (mEnvelope >= 0.0)
			mEnvelope += moment.seconds;
		if (restarts) {
			if (moment.jumped)
				mTriggers = 0;
			if (moment.jumped || !mStarted)
				Trigger(moment.beat);
			if (moment.note) {
				Trigger(moment.noteBeat);
				const f64 late = std::max(moment.beat - moment.noteBeat, 0.0) * 60.0 / moment.bpm;
				mFree = late * speed;
				mEnvelope = late;
			}
		} else {
			mAnchor = 0.0;
		}
		mStarted = true;

		f64 cycle = mFree;
		if (values[modulator::Sync] > 0.5 && moment.playing) {
			cycle = (moment.beat - mAnchor) * speed * 60.0 / moment.bpm;
			mFree = cycle;
		}
		cycle += values[modulator::Phase] / 360.0;
		mPhase = dsp::Wrap(cycle);

		const u64 draw = restarts ? mTriggers : 0;
		const f64 level = dsp::Lerp(modulator::GetLane(values, pattern, 0, cycle, draw), modulator::GetLane(values, pattern, 1, cycle, draw), values[modulator::XFade] * 0.01);
		const f64 envelope = values[modulator::Envelope] * 0.01;
		const f64 scale = 1.0 - envelope + (envelope > 0.0 ? envelope * GetEnvelope(values) : 0.0);
		const f64 wanted = std::clamp(values[modulator::Offset] * 0.01 + values[modulator::Depth] * 0.01 * scale * level, 0.0, 1.0);
		const f64 glide = values[modulator::Glide];
		if (mSnap || glide <= 0.0)
			mValue = wanted;
		else
			mValue += (wanted - mValue) * -std::expm1(-moment.seconds * 1000.0 / glide);
		mSnap = false;
		return mValue;
	}
}
