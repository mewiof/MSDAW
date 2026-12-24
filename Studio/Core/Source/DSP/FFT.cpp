#include "DSP/FFT.h"

#include "DSP/Math.h"

namespace daw::dsp {
	namespace {
		struct Pass {
			const f32* inReal;
			const f32* inImaginary;
			f32* outReal;
			f32* outImaginary;
			usize length;
			usize stride;
		};
	}

	static void PassFour(const Pass& pass, const f32* cosine, const f32* sine) {
		const usize quarter = pass.length / 4;
		const usize s = pass.stride;
		for (usize p = 0; p < quarter; ++p) {
			const f32 c1 = cosine[p * s];
			const f32 s1 = sine[p * s];
			const f32 c2 = cosine[2 * p * s];
			const f32 s2 = sine[2 * p * s];
			const f32 c3 = cosine[3 * p * s];
			const f32 s3 = sine[3 * p * s];
			const f32* __restrict inReal = pass.inReal + p * s;
			const f32* __restrict inImaginary = pass.inImaginary + p * s;
			f32* __restrict outReal = pass.outReal + 4 * p * s;
			f32* __restrict outImaginary = pass.outImaginary + 4 * p * s;
			const usize step = quarter * s;
			for (usize q = 0; q < s; ++q) {
				const f32 ar = inReal[q];
				const f32 ai = inImaginary[q];
				const f32 br = inReal[q + step];
				const f32 bi = inImaginary[q + step];
				const f32 cr = inReal[q + 2 * step];
				const f32 ci = inImaginary[q + 2 * step];
				const f32 dr = inReal[q + 3 * step];
				const f32 di = inImaginary[q + 3 * step];
				const f32 sumR = ar + cr;
				const f32 sumI = ai + ci;
				const f32 differenceR = ar - cr;
				const f32 differenceI = ai - ci;
				const f32 crossR = br + dr;
				const f32 crossI = bi + di;
				const f32 turnedR = di - bi;
				const f32 turnedI = br - dr;
				outReal[q] = sumR + crossR;
				outImaginary[q] = sumI + crossI;
				const f32 oneR = differenceR - turnedR;
				const f32 oneI = differenceI - turnedI;
				outReal[q + s] = oneR * c1 - oneI * s1;
				outImaginary[q + s] = oneR * s1 + oneI * c1;
				const f32 twoR = sumR - crossR;
				const f32 twoI = sumI - crossI;
				outReal[q + 2 * s] = twoR * c2 - twoI * s2;
				outImaginary[q + 2 * s] = twoR * s2 + twoI * c2;
				const f32 threeR = differenceR + turnedR;
				const f32 threeI = differenceI + turnedI;
				outReal[q + 3 * s] = threeR * c3 - threeI * s3;
				outImaginary[q + 3 * s] = threeR * s3 + threeI * c3;
			}
		}
	}

	static void PassTwo(const Pass& pass) {
		const usize s = pass.stride;
		for (usize q = 0; q < s; ++q) {
			const f32 ar = pass.inReal[q];
			const f32 ai = pass.inImaginary[q];
			const f32 br = pass.inReal[q + s];
			const f32 bi = pass.inImaginary[q + s];
			pass.outReal[q] = ar + br;
			pass.outImaginary[q] = ai + bi;
			pass.outReal[q + s] = ar - br;
			pass.outImaginary[q + s] = ai - bi;
		}
	}

	FFT::FFT(usize size) : mSize(size) {
		for (usize i = 0; i < size * 3 / 4 + 1; ++i) {
			mCosine.push_back((f32)std::cos(kTau * (f64)i / (f64)size));
			mSine.push_back((f32)-std::sin(kTau * (f64)i / (f64)size));
		}
		for (std::vector<f32>& scratch : mScratch)
			scratch.resize(size);
	}

	void FFT::Forward(f32* real, f32* imaginary) {
		f32* in[2] = {real, imaginary};
		f32* out[2] = {mScratch[0].data(), mScratch[1].data()};
		usize length = mSize;
		for (usize stride = 1; length > 1;) {
			const Pass pass = {in[0], in[1], out[0], out[1], length, stride};
			const usize radix = length == 2 ? 2 : 4;
			if (radix == 2)
				PassTwo(pass);
			else
				PassFour(pass, mCosine.data(), mSine.data());
			length /= radix;
			stride *= radix;
			std::swap(in[0], out[0]);
			std::swap(in[1], out[1]);
		}
		if (in[0] != real) {
			std::copy_n(in[0], mSize, real);
			std::copy_n(in[1], mSize, imaginary);
		}
	}
}
