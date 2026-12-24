#include "Devices/Analyzer.h"

#include "DSP/Math.h"
#include "DSP/Spectrum.h"

namespace daw {
	namespace {
		constexpr f64 kLevelMs = 300.0;
		constexpr f64 kOffsetMs = 1000.0;
		constexpr f32 kTruePeakFrom = 0.25f;
		constexpr f64 kFallMs = 47.0;
		constexpr f64 kHeldFallDbPerSecond = 12.0;
		constexpr f64 kTiltPivot = 1000.0;
	}

	void AnalyzerProcessor::PrepareBuffers() {
		mLoudness.Prepare(GetRate());
		mLevelStep = dsp::OnePoleStep(kLevelMs, GetRate());
		mOffsetStep = dsp::OnePoleStep(kOffsetMs, GetRate());
		mMonitor->sampleRate.store(GetRate(), std::memory_order_relaxed);
	}

	void AnalyzerProcessor::ResetState() {
		mLoudness.Reset();
		for (dsp::TruePeakMeter& meter : mTruePeak)
			meter.Reset();
		mHeldPeak = {};
		mSquares = {};
		mOffsets = {};
		mProduct = 0.0;
		mMonitor->step.store({}, std::memory_order_relaxed);
	}

	void AnalyzerProcessor::Render(ProcessContext& context, u32 begin, u32 end) {
		if (mMonitor->reset.exchange(false, std::memory_order_relaxed))
			ResetState();
		const f32* const channels[2] = {context.left + begin, context.right + begin};
		const u32 frames = end - begin;
		for (u32 i = 0; i < frames; ++i) {
			const f64 left = channels[0][i];
			const f64 right = channels[1][i];
			mSquares[0] += (left * left - mSquares[0]) * mLevelStep;
			mSquares[1] += (right * right - mSquares[1]) * mLevelStep;
			mProduct += (left * right - mProduct) * mLevelStep;
			mOffsets[0] += (left - mOffsets[0]) * mOffsetStep;
			mOffsets[1] += (right - mOffsets[1]) * mOffsetStep;
			if (mLoudness.Add((f32)left, (f32)right)) {
				mMonitor->loudness.Push(mLoudness.GetStep());
				mMonitor->step.store(mLoudness.GetStep(), std::memory_order_relaxed);
			}
		}
		for (u32 channel = 0; channel < 2; ++channel) {
			f32 peak = 0.0f;
			for (u32 i = 0; i < frames; ++i)
				peak = std::max(peak, std::abs(channels[channel][i]));
			peak = std::max(peak, mTruePeak[channel].Measure(channels[channel], frames, peak < kTruePeakFrom));
			mHeldPeak[channel] = std::max(mHeldPeak[channel], peak);
			mMonitor->peak[channel].store(peak, std::memory_order_relaxed);
			mMonitor->heldPeak[channel].store(mHeldPeak[channel], std::memory_order_relaxed);
			mMonitor->level[channel].store((f32)std::sqrt(mSquares[channel]), std::memory_order_relaxed);
			mMonitor->offset[channel].store((f32)mOffsets[channel], std::memory_order_relaxed);
		}
		const f64 both = std::sqrt(mSquares[0] * mSquares[1]);
		mMonitor->correlation.store(both > 1e-12 ? (f32)std::clamp(mProduct / both, -1.0, 1.0) : 1.0f, std::memory_order_relaxed);
		mMonitor->beat.store(context.play.beat + end * context.play.GetBeatsPerFrame(), std::memory_order_relaxed);
		mMonitor->beatsPerFrame.store(context.play.playing ? context.play.GetBeatsPerFrame() : 0.0, std::memory_order_relaxed);
		mMonitor->tap.Write(channels[0], channels[1], frames);
	}

	AnalyzerReadout::AnalyzerReadout(std::shared_ptr<AnalyzerMonitor> monitor) : mMonitor(std::move(monitor)) {
		for (u32 trace = 0; trace < 2; ++trace) {
			mReal[trace].resize(kTransform / 2 + 1);
			mImaginary[trace].resize(kTransform / 2 + 1);
			mSpectrum[trace].assign(kPoints, kFloorDb);
			mHeld[trace].assign(kPoints, kFloorDb);
		}
		mSpectrogram.assign(kColumns * kRows, kFloorDb);
	}

	void AnalyzerReadout::Clear() {
		mMonitor->reset.store(true, std::memory_order_relaxed);
		dsp::LoudnessStep step;
		while (mMonitor->loudness.Pop(step)) {}
		mHistory.Clear();
		mIntegrated = dsp::kNoLoudness;
		mRange = 0.0f;
		for (std::vector<f32>& held : mHeld)
			std::fill(held.begin(), held.end(), kFloorDb);
		std::fill(mSpectrogram.begin(), mSpectrogram.end(), kFloorDb);
	}

	f32 AnalyzerReadout::GetMomentary() const {
		return dsp::ToLoudness(mMonitor->step.load(std::memory_order_relaxed).momentary);
	}

	f32 AnalyzerReadout::GetShortTerm() const {
		return dsp::ToLoudness(mMonitor->step.load(std::memory_order_relaxed).shortTerm);
	}

	void AnalyzerReadout::RefreshLoudness() {
		dsp::LoudnessStep step;
		bool added = false;
		while (mMonitor->loudness.Pop(step)) {
			mHistory.Add(step);
			added = true;
		}
		if (!added)
			return;
		mIntegrated = mHistory.GetIntegrated();
		mRange = mHistory.GetRange();
	}

	void AnalyzerReadout::RefreshCrest() {
		constexpr usize kFrames = 16384;
		std::vector<f32> left(kFrames);
		std::vector<f32> right(kFrames);
		mMonitor->tap.Read(left.data(), right.data(), kFrames, mMonitor->tap.GetEnd());
		f32 peak = 0.0f;
		f64 squares = 0.0;
		for (usize i = 0; i < kFrames; ++i) {
			peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
			squares += (f64)left[i] * left[i] + (f64)right[i] * right[i];
		}
		const f64 level = std::sqrt(squares / (kFrames * 2.0));
		mCrestDb = level > 1e-9 ? (f32)(dsp::GainToDb(peak) - dsp::GainToDb(level)) : 0.0f;
	}

	void AnalyzerReadout::MeasureBands() {
		const f64 binHz = mMonitor->sampleRate.load(std::memory_order_relaxed) / kTransform;
		const f64 ratio = analyzer::kMaxFrequency / analyzer::kMinFrequency;
		for (usize i = 0; i < kBands; ++i) {
			Band& band = mBands[i];
			band.low = analyzer::kMinFrequency * std::pow(ratio, (f64)i / kBands);
			band.high = analyzer::kMinFrequency * std::pow(ratio, (f64)(i + 1) / kBands);
			const usize first = std::max<usize>((usize)(band.low / binHz), 1);
			const usize last = std::max(std::min((usize)std::ceil(band.high / binHz), kTransform / 2 - 1), first);
			f64 left = 0.0;
			f64 right = 0.0;
			f64 cross = 0.0;
			f64 highest = 0.0;
			for (usize bin = first; bin <= last; ++bin) {
				const f64 leftReal = mReal[0][bin];
				const f64 leftImaginary = mImaginary[0][bin];
				const f64 rightReal = mReal[1][bin];
				const f64 rightImaginary = mImaginary[1][bin];
				const f64 leftPower = leftReal * leftReal + leftImaginary * leftImaginary;
				const f64 rightPower = rightReal * rightReal + rightImaginary * rightImaginary;
				left += leftPower;
				right += rightPower;
				cross += leftReal * rightReal + leftImaginary * rightImaginary;
				highest = std::max({highest, leftPower, rightPower});
			}
			const f64 both = std::sqrt(left * right);
			band.correlation = both > 1e-18 ? (f32)std::clamp(cross / both, -1.0, 1.0) : 1.0f;
			band.width = left + right > 1e-18 ? (f32)std::clamp((left + right - 2.0 * cross) / (2.0 * (left + right)), 0.0, 1.0) : 0.0f;
			band.levelDb = (f32)dsp::GainToDb(std::sqrt(highest));
		}
	}

	void AnalyzerReadout::RefreshSpectrum(u32 channelMode, f32 tiltDb, f64 seconds) {
		std::vector<f32> left(kTransform);
		std::vector<f32> right(kTransform);
		mMonitor->tap.Read(left.data(), right.data(), kTransform, mMonitor->tap.GetEnd());
		const dsp::spectrum::Bins bins[2] = {{mReal[0], mImaginary[0]}, {mReal[1], mImaginary[1]}};
		dsp::spectrum::TransformPair(mTransform, left, right, bins[0], bins[1]);
		MeasureBands();
		if (channelMode != analyzer::LeftRight) {
			for (usize i = 0; i <= kTransform / 2; ++i) {
				const f32 real[2] = {mReal[0][i], mReal[1][i]};
				const f32 imaginary[2] = {mImaginary[0][i], mImaginary[1][i]};
				mReal[0][i] = (real[0] + real[1]) * 0.5f;
				mReal[1][i] = (real[0] - real[1]) * 0.5f;
				mImaginary[0][i] = (imaginary[0] + imaginary[1]) * 0.5f;
				mImaginary[1][i] = (imaginary[0] - imaginary[1]) * 0.5f;
			}
		}
		const f32 fall = dsp::OnePoleStep(kFallMs, 1.0 / std::max(seconds, 1e-4));
		const f32 heldFall = (f32)(kHeldFallDbPerSecond * seconds);
		std::vector<f32> fresh(kPoints);
		for (u32 trace = 0; trace < 2; ++trace) {
			if (trace == 1 && channelMode == analyzer::Mono) {
				std::fill(mSpectrum[1].begin(), mSpectrum[1].end(), kFloorDb);
				std::fill(mHeld[1].begin(), mHeld[1].end(), kFloorDb);
				continue;
			}
			dsp::spectrum::FoldToAxis(bins[trace], mMonitor->sampleRate.load(std::memory_order_relaxed), analyzer::kMinFrequency, analyzer::kMaxFrequency, fresh);
			for (usize point = 0; point < kPoints; ++point) {
				const f64 frequency = dsp::spectrum::GetPointFrequency(point, kPoints, analyzer::kMinFrequency, analyzer::kMaxFrequency);
				const f32 level = fresh[point] + tiltDb * (f32)std::log2(frequency / kTiltPivot);
				f32& shown = mSpectrum[trace][point];
				shown = level > shown ? level : shown + (level - shown) * fall;
				f32& held = mHeld[trace][point];
				held = std::max(shown, held - heldFall);
			}
		}
		mColumnTime += seconds;
		if (mColumnTime < 1.0 / kColumnsPerSecond)
			return;
		mColumnTime = std::fmod(mColumnTime, 1.0 / kColumnsPerSecond);
		for (usize row = 0; row < kRows; ++row) {
			const usize first = row * kPoints / kRows;
			const usize last = std::max((row + 1) * kPoints / kRows, first + 1);
			mSpectrogram[mColumn * kRows + row] = *std::max_element(mSpectrum[0].begin() + first, mSpectrum[0].begin() + last);
		}
		mColumn = (mColumn + 1) % kColumns;
	}

	u64 AnalyzerReadout::FindScopeStart(u32 trigger, usize frames) const {
		const u64 end = mMonitor->tap.GetEnd();
		const u64 newest = end > frames ? end - frames : 0;
		const usize reach = mMonitor->tap.GetCapacity() / 2;
		if (trigger == analyzer::Edge) {
			std::vector<f32> left(reach);
			std::vector<f32> right(reach);
			mMonitor->tap.Read(left.data(), right.data(), reach, newest);
			for (usize i = reach - 1; i > 0; --i) {
				if (left[i - 1] + right[i - 1] <= 0.0f && left[i] + right[i] > 0.0f)
					return newest > reach - i ? newest - (reach - i) : 0;
			}
		}
		const f64 beatsPerFrame = mMonitor->beatsPerFrame.load(std::memory_order_relaxed);
		if (trigger == analyzer::Beat && beatsPerFrame > 0.0) {
			const f64 beat = mMonitor->beat.load(std::memory_order_relaxed);
			const f64 boundary = std::floor(beat - frames * beatsPerFrame);
			const f64 back = (beat - boundary) / beatsPerFrame;
			if (boundary >= 0.0 && back < (f64)std::min<u64>(end, mMonitor->tap.GetCapacity()))
				return end - (u64)std::llround(back);
		}
		return newest;
	}
}
