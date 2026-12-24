#include "DSP/Sinc.h"

#include "DSP/Math.h"

#include <array>
#include <map>

namespace daw::dsp {
	namespace {
		constexpr f64 kBaseReach = 32.0;
		constexpr f64 kMaxReach = 256.0;
		constexpr f64 kWindowShape = 9.0;
		constexpr f64 kPassBand = 0.92;
		constexpr f64 kStepsPerOctave = 12.0;
	}

	static f64 Bessel(f64 x) {
		f64 sum = 1.0;
		f64 term = 1.0;
		for (u32 k = 1; k < 40; ++k) {
			term *= x * x * 0.25 / (k * k);
			sum += term;
		}
		return sum;
	}

	std::shared_ptr<const SincKernel> SincKernel::Get(f64 speed) {
		static std::map<i32, std::shared_ptr<const SincKernel>> kernels;
		const i32 step = (i32)std::ceil(std::log2(std::max(std::abs(speed), 1.0)) * kStepsPerOctave - 1e-6);
		std::shared_ptr<const SincKernel>& kernel = kernels[step];
		if (!kernel)
			kernel = std::make_shared<SincKernel>(std::exp2(-step / kStepsPerOctave));
		return kernel;
	}

	SincKernel::SincKernel(f64 cutoff) : mReach((u32)std::min(std::ceil(kBaseReach / cutoff), kMaxReach)), mTaps(mReach * 2) {
		mTable.resize((usize)(kPhases + 1) * mTaps);
		const f64 band = cutoff * kPassBand;
		for (u32 phase = 0; phase <= kPhases; ++phase) {
			f32* row = &mTable[(usize)phase * mTaps];
			f64 sum = 0.0;
			std::vector<f64> taps(mTaps);
			for (u32 tap = 0; tap < mTaps; ++tap) {
				const f64 x = (f64)tap - (mReach - 1.0) - (f64)phase / kPhases;
				const f64 edge = x / mReach;
				const f64 window = std::abs(edge) >= 1.0 ? 0.0 : Bessel(kWindowShape * std::sqrt(1.0 - edge * edge)) / Bessel(kWindowShape);
				taps[tap] = window * (std::abs(x) < 1e-9 ? band : std::sin(kPi * x * band) / (kPi * x));
				sum += taps[tap];
			}
			for (u32 tap = 0; tap < mTaps; ++tap)
				row[tap] = (f32)(taps[tap] / sum);
		}
	}

	static f32 Dot(const f32* __restrict a, const f32* __restrict b, u32 count) {
#pragma clang fp reassociate(on) contract(fast)
		f32 sum = 0.0f;
		for (u32 i = 0; i < count; ++i)
			sum += a[i] * b[i];
		return sum;
	}

	void SincKernel::Read(const f32* leftIn, const f32* rightIn, usize sourceFrames, f64 position, f64 step, f32* left, f32* right, u32 frames) const {
		if (std::abs(step) == 1.0 && position == std::floor(position)) {
			const i64 direction = (i64)step;
			for (u32 i = 0; i < frames; ++i) {
				const i64 at = (i64)position + direction * i;
				const bool inside = at >= 0 && at < (i64)sourceFrames;
				left[i] = inside ? leftIn[at] : 0.0f;
				right[i] = inside ? rightIn[at] : 0.0f;
			}
			return;
		}
		std::array<f32, (usize)kMaxReach * 2> kernel;
		std::array<f32, (usize)kMaxReach * 2> edge[2];
		for (u32 i = 0; i < frames; ++i) {
			const f64 at = position + step * i;
			const f64 whole = std::floor(at);
			const f64 phase = (at - whole) * kPhases;
			const u32 row = (u32)phase;
			const f32 between = (f32)(phase - row);
			const f32* first = &mTable[(usize)row * mTaps];
			const f32* second = first + mTaps;
			for (u32 tap = 0; tap < mTaps; ++tap)
				kernel[tap] = first[tap] + (second[tap] - first[tap]) * between;

			const i64 start = (i64)whole - (mReach - 1);
			if (start + (i64)mTaps <= 0 || start >= (i64)sourceFrames) {
				left[i] = 0.0f;
				right[i] = 0.0f;
				continue;
			}
			const f32* from[2] = {leftIn + start, rightIn + start};
			if (start < 0 || start + (i64)mTaps > (i64)sourceFrames) {
				for (u32 tap = 0; tap < mTaps; ++tap) {
					const i64 index = start + tap;
					const bool inside = index >= 0 && index < (i64)sourceFrames;
					edge[0][tap] = inside ? leftIn[index] : 0.0f;
					edge[1][tap] = inside ? rightIn[index] : 0.0f;
				}
				from[0] = edge[0].data();
				from[1] = edge[1].data();
			}
			left[i] = Dot(from[0], kernel.data(), mTaps);
			right[i] = leftIn == rightIn ? left[i] : Dot(from[1], kernel.data(), mTaps);
		}
	}
}
