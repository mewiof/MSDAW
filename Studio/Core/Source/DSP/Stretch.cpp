#include "DSP/Stretch.h"

#include "DSP/Math.h"

#include <bit>

namespace daw::dsp {
	namespace {
		constexpr usize kSmallestTransform = 1024;
		constexpr usize kMaxBins = 8192 / 2 + 1;

		constexpr usize kCompared = 512;
		constexpr usize kCoarse = 4;
		constexpr usize kMaxReach = 4096;

		constexpr f64 kSliceLead = 64.0;
		constexpr f64 kSliceFade = 64.0;
		constexpr f64 kSpectralEdge = 0.8;

		constexpr f64 kEnvelopeWidth = 350.0;
		constexpr f64 kMaxFormantGain = 16.0;
	}

	static f64 GetScatter(i64 grain) {
		u32 x = (u32)(grain * 2654435761LL);
		x ^= x >> 16;
		x *= 0x7FEB352D;
		x ^= x >> 15;
		x *= 0x846CA68B;
		x ^= x >> 16;
		return x / 2147483647.5 - 1.0;
	}

	static f32 Correlate(const f32* __restrict a, const f32* __restrict b, usize count, usize stride) {
#pragma clang fp reassociate(on) contract(fast)
		f32 product = 0.0f;
		f32 energy = 0.0f;
		for (usize i = 0; i < count; i += stride) {
			product += a[i] * b[i];
			energy += b[i] * b[i];
		}
		return product / std::sqrt(energy + 1e-9f);
	}

	void StretchSource::Read(f64 position, f64 step, f32* leftOut, f32* rightOut, u32 count) const {
		if (reversed)
			kernel->Read(left, right, frames, (f64)frames - 1.0 - position, -step, leftOut, rightOut, count);
		else
			kernel->Read(left, right, frames, position, step, leftOut, rightOut, count);
	}

	Stretcher::Stretcher() {
		for (u32 channel = 0; channel < 2; ++channel) {
			mSum[channel].assign(kRing, 0.0f);
			mGrainAudio[channel].assign(kLongestGrain, 0.0f);
			mTurn[channel].assign(kMaxBins, 0.0f);
			mWork[channel].assign(kLargestTransform, 0.0f);
		}
		for (u32 part = 0; part < 4; ++part) {
			mLast[part].assign(kMaxBins, 0.0f);
			mCurrent[part].assign(kMaxBins, 0.0f);
			mBefore[part].assign(kMaxBins, 0.0f);
		}
		mWeight.assign(kRing, 0.0f);
		mPower.assign(kMaxBins, 0.0f);
		mEnvelope.assign(kMaxBins + 1, 0.0);
		mTarget.assign(kCompared, 0.0f);
		mCandidates.assign(kCompared + 2 * kMaxReach, 0.0f);
		mOther.assign(kCompared + 2 * kMaxReach, 0.0f);
		for (usize size = kSmallestTransform; size <= kLargestTransform; size *= 2)
			mTransforms.push_back(std::make_unique<FFT>(size));
	}

	FFT& Stretcher::GetTransform(usize size) {
		return *mTransforms[std::countr_zero(size) - std::countr_zero(kSmallestTransform)];
	}

	void Stretcher::Start(const StretchSource& source, const StretchSettings& settings, const SourceMap& map, i64 at) {
		mSettings = settings;
		if (settings.method == StretchSettings::Method::Spectral) {
			const f64 size = std::clamp(settings.grainFrames, (f64)kSmallestTransform, (f64)kLargestTransform);
			mSettings.grainFrames = std::exp2(std::round(std::log2(size)));
			mSettings.overlap = 4;
		} else {
			mSettings.grainFrames = std::clamp(settings.grainFrames, 256.0, (f64)kLongestGrain - 2.0);
		}
		mHop = mSettings.grainFrames / mSettings.overlap;
		mHalf = mSettings.grainFrames * 0.5;
		const f64 position = map.GetPosition((f64)at + kSliceLead) + 1.0;
		EnterSlice(source, map, std::upper_bound(source.onsets.begin(), source.onsets.end(), position) - source.onsets.begin());
		const f64 origin = mSlice.hasStart ? mSlice.start : 0.0;
		mCenter = origin + (std::floor(((f64)at - mHalf - origin) / mHop) + 1.0) * mHop;
		if (mSlice.hasStart)
			mCenter = std::max(mCenter, origin);
		mNext = at;
		mRunning = true;
		for (u32 channel = 0; channel < 2; ++channel)
			std::fill(mSum[channel].begin(), mSum[channel].end(), 0.0f);
		std::fill(mWeight.begin(), mWeight.end(), 0.0f);
	}

	void Stretcher::EnterSlice(const StretchSource& source, const SourceMap& map, usize next) {
		mNextOnset = next;
		mSlice = {};
		const f64 lead = kSliceLead * mSettings.readStep;
		if (next > 0 && next <= source.onsets.size()) {
			mSlice.hasStart = true;
			mSlice.sourceStart = source.onsets[next - 1] - lead;
			mSlice.start = std::round(map.GetFrame(source.onsets[next - 1])) - kSliceLead;
		}
		if (next < source.onsets.size()) {
			mSlice.hasEnd = true;
			mSlice.sourceEnd = source.onsets[next] - lead;
			mSlice.end = std::round(map.GetFrame(source.onsets[next])) - kSliceLead;
		}
		mFirst = true;
	}

	void Stretcher::Render(const StretchSource& source, const StretchSettings& settings, const SourceMap& map, i64 at, u32 frames, f32* left, f32* right) {
		const bool starts = !mRunning || at != mNext || settings.method != mSettings.method || settings.readStep != mSettings.readStep;
		if (starts)
			Start(source, settings, map, at);
		mSettings.pitchRatio = settings.pitchRatio;
		mSettings.formants = settings.formants;
		mSettings.fade = settings.fade;
		mSettings.reach = std::clamp(settings.reach, 0.0, (f64)kMaxReach - 2.0);
		constexpr usize kMask = kRing - 1;
		const f64 until = (f64)(at + frames) + (starts ? 0.0 : mLead * mHop);
		for (;;) {
			const bool ends = mSlice.hasEnd && mCenter >= mSlice.end;
			if ((ends ? mSlice.end - kSliceFade : mCenter - mHalf) >= until)
				break;
			if (ends) {
				mCenter = mSlice.end;
				EnterSlice(source, map, mNextOnset + 1);
			}
			if (mSettings.method == StretchSettings::Method::Spectral)
				AddSpectrum(source, map);
			else
				AddGrain(source, map);
			mCenter += mHop;
			mFirst = false;
		}
		for (u32 i = 0; i < frames; ++i) {
			const usize slot = (usize)(at + i) & kMask;
			const f32 weight = mWeight[slot];
			const f32 scale = weight > 1e-4f ? 1.0f / weight : 0.0f;
			left[i] = mSum[0][slot] * scale;
			right[i] = mSum[1][slot] * scale;
			mSum[0][slot] = 0.0f;
			mSum[1][slot] = 0.0f;
			mWeight[slot] = 0.0f;
		}
		mNext = at + frames;
	}

	f32 Stretcher::GetShare(i64 frame) const {
		f64 share = 1.0;
		if (mSlice.hasStart)
			share = std::clamp(((f64)frame - mSlice.start) / kSliceFade + 1.0, 0.0, 1.0);
		if (mSlice.hasEnd)
			share *= std::clamp((mSlice.end - (f64)frame) / kSliceFade, 0.0, 1.0);
		return (f32)share;
	}

	void Stretcher::ReadAround(const StretchSource& source, f64 position, f64 lead, f32* left, f32* right, u32 frames) {
		const f64 step = mSettings.readStep;
		const f64 first = position - lead * step;
		source.Read(first, step, left, right, frames);
		if (!mSlice.hasEnd)
			return;
		const f64 fade = kSliceFade * step;
		const i64 from = (i64)std::floor((mSlice.sourceEnd - first) / step);
		for (u32 i = (u32)std::clamp<i64>(from, 0, frames); i < frames; ++i) {
			const f32 level = (f32)std::clamp(1.0 - (first + i * step - mSlice.sourceEnd) / fade, 0.0, 1.0);
			left[i] *= level;
			right[i] *= level;
		}
	}

	std::pair<f64, f64> Stretcher::GetRoom(f64 half) const {
		const f64 reach = half * mSettings.readStep;
		const f64 lowest = mSlice.hasStart ? std::min(GetHead(), mSlice.sourceStart + reach) : -1e30;
		const f64 highest = mSlice.hasEnd ? std::max(GetTail(), mSlice.sourceEnd - reach) : 1e30;
		if (lowest <= highest)
			return {lowest, highest};
		// the slice is shorter than a grain: its middle repeats until the last one, past its end there's only silence
		const bool isLast = mCenter > mSlice.start && mCenter + mHop >= mSlice.end;
		const f64 place = isLast ? GetTail() : std::clamp((mSlice.sourceStart + mSlice.sourceEnd) * 0.5, GetTail(), GetHead());
		return {place, place};
	}

	f64 Stretcher::Place(const StretchSource& source, const SourceMap& map) {
		const bool spectral = mSettings.method == StretchSettings::Method::Spectral;
		const f64 step = mSettings.readStep;
		const f64 half = spectral ? mHalf * kSpectralEdge : mHalf;
		const f64 wanted = map.GetPosition(mCenter);
		const f64 natural = mFirst ? wanted : mLastPosition + mHop * step;

		const f64 head = GetHead();
		const f64 tail = GetTail();
		const auto [lowest, highest] = GetRoom(half);
		if (lowest == highest || (mSlice.hasStart && mCenter - mSlice.start <= half))
			return lowest;
		if (spectral)
			return std::clamp(wanted, lowest, highest);

		const f64 drift = mSettings.drift * step;
		const auto fits = [&](f64 position) { return position >= lowest && position <= highest + 1.0 && std::abs(position - wanted) <= drift; };
		if (mFirst) {
			if (mSlice.hasStart && fits(head))
				return head;
			if (mSlice.hasEnd && fits(tail))
				return tail;
			return std::clamp(wanted, lowest, highest);
		}
		if (fits(natural))
			return natural;
		const f64 reach = std::min(mSettings.reach * step, (highest - lowest) * 0.5);
		const bool finish = mSlice.hasEnd && tail < natural && fits(tail);
		return Align(source, std::clamp(finish ? tail - reach : wanted, lowest + reach, highest - reach), natural);
	}

	f64 Stretcher::Align(const StretchSource& source, f64 wanted, f64 natural) {
		const f64 step = mSettings.readStep;
		const f64 reach = mSettings.reach * step;
		source.Read(natural, step, mTarget.data(), mOther.data(), kCompared);
		f32 sumPower = 0.0f;
		f32 differencePower = 0.0f;
		for (usize i = 0; i < kCompared; ++i) {
			sumPower += (mTarget[i] + mOther[i]) * (mTarget[i] + mOther[i]);
			differencePower += (mTarget[i] - mOther[i]) * (mTarget[i] - mOther[i]);
		}
		const f32 sign = sumPower >= differencePower ? 1.0f : -1.0f;
		for (usize i = 0; i < kCompared; ++i)
			mTarget[i] += mOther[i] * sign;
		const usize steps = (usize)(mSettings.reach * 2.0);
		source.Read(wanted - reach, step, mCandidates.data(), mOther.data(), (u32)(kCompared + steps));
		for (usize i = 0; i < kCompared + steps; ++i)
			mCandidates[i] += mOther[i] * sign;

		usize best = 0;
		f32 highest = -1e30f;
		const auto search = [&](usize from, usize to, usize stride) {
			highest = -1e30f;
			for (usize i = from; i <= to; i += stride) {
				const f32 score = Correlate(mTarget.data(), mCandidates.data() + i, kCompared, stride);
				if (score > highest) {
					highest = score;
					best = i;
				}
			}
		};
		search(0, steps, kCoarse);
		search(best > kCoarse ? best - kCoarse : 0, std::min(best + kCoarse, steps), 1);
		f64 between = 0.0;
		if (best > 0 && best < steps) {
			const f64 before = Correlate(mTarget.data(), mCandidates.data() + best - 1, kCompared, 1);
			const f64 after = Correlate(mTarget.data(), mCandidates.data() + best + 1, kCompared, 1);
			const f64 bend = before - 2.0 * highest + after;
			if (bend < 0.0)
				between = std::clamp(0.5 * (before - after) / bend, -0.5, 0.5);
		}
		return wanted - reach + ((f64)best + between) * step;
	}

	void Stretcher::AddGrain(const StretchSource& source, const SourceMap& map) {
		constexpr usize kMask = kRing - 1;
		f64 position = 0.0;
		if (mSettings.method == StretchSettings::Method::Scattered) {
			const auto [lowest, highest] = GetRoom(mHalf);
			position = map.GetPosition(mCenter) + GetScatter((i64)std::llround(mCenter / mHop)) * mSettings.reach * mSettings.readStep;
			position = std::clamp(position, lowest, highest);
		} else {
			position = Place(source, map);
		}
		mLastPosition = position;

		const i64 first = (i64)std::ceil(mCenter - mHalf);
		const i64 last = (i64)std::floor(mCenter + mHalf);
		const u32 frames = (u32)(last - first + 1);
		ReadAround(source, position, mCenter - (f64)first, mGrainAudio[0].data(), mGrainAudio[1].data(), frames);
		const f64 fade = std::max(mHalf * std::clamp(mSettings.fade, 0.0, 1.0), 48.0);
		for (u32 i = (u32)std::clamp<i64>(mNext - first, 0, frames); i < frames; ++i) {
			const f64 inside = mHalf - std::abs((f64)(first + i) - mCenter);
			const f32 window = (inside >= fade ? 1.0f : (f32)(0.5 - 0.5 * std::cos(kPi * inside / fade))) * GetShare(first + i);
			const usize slot = (usize)(first + i) & kMask;
			mSum[0][slot] += mGrainAudio[0][i] * window;
			mSum[1][slot] += mGrainAudio[1][i] * window;
			mWeight[slot] += window;
		}
	}

	void Stretcher::Analyze(const StretchSource& source, f64 center, FFT& fft, f32* const spectrum[4]) {
		const usize size = fft.GetSize();
		f32* real = mWork[0].data();
		f32* imaginary = mWork[1].data();
		ReadAround(source, center, (f64)size * 0.5, real, imaginary, (u32)size);
		for (usize i = 0; i < size; ++i) {
			const f32 window = (f32)(0.5 - 0.5 * std::cos(kTau * (f64)i / (f64)size));
			real[i] *= window;
			imaginary[i] *= window;
		}
		fft.Forward(real, imaginary);
		for (usize bin = 0; bin <= size / 2; ++bin) {
			const usize mirror = (size - bin) & (size - 1);
			spectrum[0][bin] = (real[bin] + real[mirror]) * 0.5f;
			spectrum[1][bin] = (imaginary[bin] - imaginary[mirror]) * 0.5f;
			spectrum[2][bin] = (imaginary[bin] + imaginary[mirror]) * 0.5f;
			spectrum[3][bin] = (real[mirror] - real[bin]) * 0.5f;
		}
	}

	void Stretcher::ShapeFormants(usize half, f32* const spectrum[4]) {
		const f64 binHz = mSettings.sampleRate / (f64)(half * 2);
		const usize width = std::max<usize>((usize)(kEnvelopeWidth / binHz), 2);
		mEnvelope[0] = 0.0;
		for (usize bin = 0; bin <= half; ++bin)
			mEnvelope[bin + 1] = mEnvelope[bin] + mPower[bin];
		const auto level = [&](f64 at) {
			const usize bin = std::min((usize)at, half);
			const usize from = bin > width ? bin - width : 0;
			const usize to = std::min(bin + width, half) + 1;
			return (mEnvelope[to] - mEnvelope[from]) / (f64)(to - from) + 1e-12;
		};
		for (usize bin = 0; bin <= half; ++bin) {
			const f64 ratio = level((f64)bin * mSettings.pitchRatio) / level((f64)bin);
			const f32 gain = (f32)std::clamp(std::pow(ratio, 0.5 * mSettings.formants), 1.0 / kMaxFormantGain, kMaxFormantGain);
			for (u32 part = 0; part < 4; ++part)
				spectrum[part][bin] *= gain;
		}
	}

	void Stretcher::AddSpectrum(const StretchSource& source, const SourceMap& map) {
		constexpr usize kMask = kRing - 1;
		const usize size = (usize)mSettings.grainFrames;
		const usize half = size / 2;
		FFT& fft = GetTransform(size);
		f32* const current[4] = {mCurrent[0].data(), mCurrent[1].data(), mCurrent[2].data(), mCurrent[3].data()};
		const i64 center = std::llround(mCenter);
		const f64 exact = Place(source, map) + ((f64)center - mCenter) * mSettings.readStep;
		const f64 position = mSettings.readStep == 1.0 ? std::round(exact) : exact;
		Analyze(source, position, fft, current);
		for (usize bin = 0; bin <= half; ++bin)
			mPower[bin] = current[0][bin] * current[0][bin] + current[1][bin] * current[1][bin] + current[2][bin] * current[2][bin] + current[3][bin] * current[3][bin];

		if (mFirst) {
			std::fill_n(mTurn[0].begin(), half + 1, 1.0f);
			std::fill_n(mTurn[1].begin(), half + 1, 0.0f);
		} else if (std::abs(position - mLastPosition - mHop * mSettings.readStep) > 1e-3) {
			f32* const before[4] = {mBefore[0].data(), mBefore[1].data(), mBefore[2].data(), mBefore[3].data()};
			Analyze(source, position - mHop * mSettings.readStep, fft, before);
			usize from = 0;
			while (from <= half) {
				usize peak = from;
				while (peak < half && mPower[peak + 1] >= mPower[peak])
					++peak;
				usize to = peak;
				while (to < half && mPower[to + 1] < mPower[to])
					++to;
				const f32 real = mLast[0][peak] * before[0][peak] + mLast[1][peak] * before[1][peak] + mLast[2][peak] * before[2][peak] + mLast[3][peak] * before[3][peak];
				const f32 imaginary = mLast[1][peak] * before[0][peak] - mLast[0][peak] * before[1][peak] + mLast[3][peak] * before[2][peak] - mLast[2][peak] * before[3][peak];
				const f32 turnReal = mTurn[0][peak] * real - mTurn[1][peak] * imaginary;
				const f32 turnImaginary = mTurn[0][peak] * imaginary + mTurn[1][peak] * real;
				const f32 length = std::sqrt(turnReal * turnReal + turnImaginary * turnImaginary);
				const bool sounds = length > 1e-20f;
				std::fill(mTurn[0].begin() + from, mTurn[0].begin() + to + 1, sounds ? turnReal / length : 1.0f);
				std::fill(mTurn[1].begin() + from, mTurn[1].begin() + to + 1, sounds ? turnImaginary / length : 0.0f);
				from = to + 1;
			}
		}
		mLastPosition = position;
		for (u32 part = 0; part < 4; ++part)
			std::copy_n(mCurrent[part].begin(), half + 1, mLast[part].begin());
		if (mSettings.formants > 0.0 && mSettings.pitchRatio != 1.0)
			ShapeFormants(half, current);

		f32* real = mWork[0].data();
		f32* imaginary = mWork[1].data();
		for (usize bin = 0; bin <= half; ++bin) {
			const f32 leftReal = current[0][bin] * mTurn[0][bin] - current[1][bin] * mTurn[1][bin];
			const f32 leftImaginary = current[0][bin] * mTurn[1][bin] + current[1][bin] * mTurn[0][bin];
			const f32 rightReal = current[2][bin] * mTurn[0][bin] - current[3][bin] * mTurn[1][bin];
			const f32 rightImaginary = current[2][bin] * mTurn[1][bin] + current[3][bin] * mTurn[0][bin];
			real[bin] = leftReal - rightImaginary;
			imaginary[bin] = leftImaginary + rightReal;
			const usize mirror = (size - bin) & (size - 1);
			real[mirror] = leftReal + rightImaginary;
			imaginary[mirror] = rightReal - leftImaginary;
		}
		for (const usize bin : {(usize)0, half}) {
			real[bin] = current[0][bin];
			imaginary[bin] = current[2][bin];
		}
		fft.Inverse(real, imaginary);
		const i64 first = center - (i64)half;
		for (usize i = (usize)std::clamp<i64>(mNext - first, 0, (i64)size); i < size; ++i) {
			const f32 window = (f32)(0.5 - 0.5 * std::cos(kTau * (f64)i / (f64)size));
			const f32 share = GetShare(first + (i64)i);
			const usize slot = (usize)(first + (i64)i) & kMask;
			mSum[0][slot] += real[i] / (f32)size * window * share;
			mSum[1][slot] += imaginary[i] / (f32)size * window * share;
			mWeight[slot] += window * window * share;
		}
	}
}
