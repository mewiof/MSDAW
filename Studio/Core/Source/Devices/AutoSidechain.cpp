#include "Devices/AutoSidechain.h"

#include "DSP/Math.h"
#include "Devices/DeviceParams.h"
#include "Model/Curve.h"

namespace daw {
	namespace {
		constexpr f32 kMaxReductionDb = -60.0f;
		constexpr f64 kLevelAttackMs = 0.5;
		constexpr f64 kLevelReleaseMs = 50.0;
		constexpr f64 kRearmSeconds = 0.030;
		constexpr f32 kRearmDb = 6.0f;
		constexpr f32 kSilenceDb = -90.0f;
	}

	namespace autosidechain {
		f64 GetEnvelopeSeconds(std::span<const f64> values) {
			return (values[Attack] + values[Hold] + values[Release]) * 0.001;
		}

		f32 GetEnvelope(std::span<const f64> values, f64 seconds, f32 start) {
			const f64 attack = values[Attack] * 0.001;
			const f64 hold = values[Hold] * 0.001;
			const f64 release = values[Release] * 0.001;
			if (seconds < 0.0 || seconds >= attack + hold + release)
				return 0.0f;
			if (seconds < attack)
				return start + (1.0f - start) * (f32)curves::Shape(seconds / attack, (f32)values[Curve]);
			if (seconds < attack + hold)
				return 1.0f;
			return 1.0f - (f32)curves::Shape((seconds - attack - hold) / release, (f32)values[Curve]);
		}

		// what the last cycle left (cycles shorter than the attack only ever rise)
		f32 GetCycleStart(std::span<const f64> values, f64 cycleSeconds) {
			return GetEnvelope(values, std::max(cycleSeconds, values[Attack] * 0.001));
		}
	}

	static f32 CornerStep(f64 hertz, f64 rate) {
		return (f32)-std::expm1(-dsp::kTau * hertz / rate);
	}

	void AutoSidechainProcessor::UpdateValues(bool) {
		mHighPassStep = CornerStep(Get(autosidechain::HighPass), GetRate());
		mLowPassStep = CornerStep(Get(autosidechain::LowPass), GetRate());
		mAttackStep = dsp::OnePoleStep(Get(autosidechain::Attack), GetRate());
		mReleaseStep = dsp::OnePoleStep(Get(autosidechain::Release), GetRate());
		mEnvelopeSeconds = autosidechain::GetEnvelopeSeconds(GetValues());
	}

	void AutoSidechainProcessor::ResetState() {
		mHighPass = 0.0f;
		mLowPass = 0.0f;
		mLevel = 0.0f;
		mReductionDb = 0.0f;
		mHoldLeft = 0;
		mArmed = true;
		mRearmLeft = 0;
		mPosition = -1.0;
		mStart = 0.0f;
		mPhase = -1.0f;
		mPointLeft = 0;
	}

	f32 AutoSidechainProcessor::Detect(f32 input) {
		mHighPass += mHighPassStep * (input - mHighPass);
		mLowPass += mLowPassStep * (input - mHighPass - mLowPass);
		return mLowPass;
	}

	f32 AutoSidechainProcessor::Follow(f32 detectorDb) {
		const f32 ratio = std::max(Get(autosidechain::Ratio), 1.0f);
		const f32 knee = Get(autosidechain::Knee);
		const f32 over = detectorDb - Get(autosidechain::Threshold);
		f32 target = 0.0f;
		if (std::abs(over) * 2.0f < knee) {
			const f32 inside = over + knee * 0.5f;
			target = (1.0f / ratio - 1.0f) * inside * inside / (2.0f * knee);
		} else if (over > 0.0f) {
			target = over / ratio - over;
		}
		target = std::max(target, kMaxReductionDb);
		if (target < mReductionDb) {
			mReductionDb += mAttackStep * (target - mReductionDb);
			mHoldLeft = (u32)(Get(autosidechain::Hold) * 0.001 * GetRate());
		} else if (mHoldLeft > 0) {
			--mHoldLeft;
		} else {
			mReductionDb += mReleaseStep * (target - mReductionDb);
		}
		return mReductionDb;
	}

	f32 AutoSidechainProcessor::Duck(f32 detectorDb) {
		const f32 threshold = Get(autosidechain::Threshold);
		if (mArmed && detectorDb > threshold) {
			mStart = autosidechain::GetEnvelope(GetValues(), mPosition, mStart);
			mPosition = 0.0;
			mArmed = false;
			mRearmLeft = (u32)(kRearmSeconds * GetRate());
		} else if (!mArmed) {
			if (mRearmLeft > 0)
				--mRearmLeft;
			else if (detectorDb < threshold - kRearmDb)
				mArmed = true;
		}
		if (mPosition < 0.0) {
			mPhase = -1.0f;
			return 0.0f;
		}
		const f32 reduction = Get(autosidechain::Depth) * autosidechain::GetEnvelope(GetValues(), mPosition, mStart);
		mPhase = (f32)(mPosition / mEnvelopeSeconds);
		mPosition += 1.0 / GetRate();
		if (mPosition >= mEnvelopeSeconds)
			mPosition = -1.0;
		return reduction;
	}

	f32 AutoSidechainProcessor::Repeat(const PlayState& play, f64 beat) {
		mPhase = -1.0f;
		if (!play.playing)
			return 0.0f;
		const f64 cycle = autosidechain::kRateBeats[GetIndex(autosidechain::Rate)];
		const f64 phase = dsp::Wrap(beat / cycle);
		mPhase = (f32)phase;
		return Get(autosidechain::Depth) * autosidechain::GetEnvelope(GetValues(), phase * cycle * 60.0 / play.bpm, mStart);
	}

	void AutoSidechainProcessor::Record(f32 detectorDb, f32 reductionDb) {
		mPointDetectorDb = std::max(mPointDetectorDb, detectorDb);
		mPointReductionDb = std::min(mPointReductionDb, reductionDb);
		if (mPointLeft-- > 0)
			return;
		const u32 write = mMonitor->write.load(std::memory_order_relaxed);
		mMonitor->points[write].detectorDb.store(mPointDetectorDb, std::memory_order_relaxed);
		mMonitor->points[write].reductionDb.store(mPointReductionDb, std::memory_order_relaxed);
		mMonitor->write.store((write + 1) % SidechainMonitor::kPoints, std::memory_order_release);
		mPointLeft = (u32)(GetRate() / SidechainMonitor::kPointsPerSecond) - 1;
		mPointDetectorDb = kSilenceDb;
		mPointReductionDb = 0.0f;
	}

	void AutoSidechainProcessor::Render(ProcessContext& context, u32 begin, u32 end) {
		const u32 mode = GetIndex(autosidechain::Mode);
		if (!context.detector && mode != autosidechain::Free) {
			ResetState();
			mMonitor->detectorDb.store(kSilenceDb, std::memory_order_relaxed);
			mMonitor->reductionDb.store(0.0f, std::memory_order_relaxed);
			mMonitor->phase.store(-1.0f, std::memory_order_relaxed);
			return;
		}
		const f32 amount = Get(autosidechain::Amount) * 0.01f;
		const f32 levelAttack = dsp::OnePoleStep(kLevelAttackMs, GetRate());
		const f32 levelRelease = dsp::OnePoleStep(kLevelReleaseMs, GetRate());
		const bool listen = mMonitor->listen.load(std::memory_order_relaxed);
		const f64 beatsPerFrame = context.play.GetBeatsPerFrame();
		if (mode == autosidechain::Free)
			mStart = autosidechain::GetCycleStart(GetValues(), autosidechain::kRateBeats[GetIndex(autosidechain::Rate)] * 60.0 / context.play.bpm);
		f32 detectorDb = kSilenceDb;
		f32 appliedDb = 0.0f;
		for (u32 i = begin; i < end; ++i) {
			const f32 detected = Detect(context.detector ? context.detector[i] : 0.0f);
			const f32 level = std::abs(detected);
			mLevel += (level > mLevel ? levelAttack : levelRelease) * (level - mLevel);
			detectorDb = 20.0f * std::log10(std::max(mLevel, 1e-6f));

			f32 reductionDb = 0.0f;
			if (mode == autosidechain::Follow)
				reductionDb = Follow(detectorDb);
			else if (mode == autosidechain::Duck)
				reductionDb = Duck(detectorDb);
			else
				reductionDb = Repeat(context.play, context.play.beat + i * beatsPerFrame);
			appliedDb = reductionDb * amount;

			if (listen) {
				context.left[i] = detected;
				context.right[i] = detected;
			} else if (appliedDb < -0.001f) {
				const f32 gain = (f32)dsp::DbToGain(appliedDb);
				context.left[i] *= gain;
				context.right[i] *= gain;
			}
			Record(detectorDb, appliedDb);
		}
		if (mode != autosidechain::Follow)
			mReductionDb = appliedDb;
		mMonitor->detectorDb.store(detectorDb, std::memory_order_relaxed);
		mMonitor->reductionDb.store(appliedDb, std::memory_order_relaxed);
		mMonitor->phase.store(mode == autosidechain::Follow ? -1.0f : mPhase, std::memory_order_relaxed);
	}
}
