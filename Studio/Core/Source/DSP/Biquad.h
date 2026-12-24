#pragma once

#include "Base/Types.h"

#include <emmintrin.h>
#include <span>

namespace daw::dsp {
	struct Biquad {
		f64 b0 = 1.0;
		f64 b1 = 0.0;
		f64 b2 = 0.0;
		f64 a1 = 0.0;
		f64 a2 = 0.0;
	};

	struct BiquadState {
		f64 z1 = 0.0;
		f64 z2 = 0.0;

		f64 Run(const Biquad& filter, f64 input) {
			const f64 output = filter.b0 * input + z1;
			z1 = filter.b1 * input - filter.a1 * output + z2;
			z2 = filter.b2 * input - filter.a2 * output;
			return output;
		}
	};

	struct BiquadPair {
		BiquadPair() = default;
		BiquadPair(const Biquad& first, const Biquad& second)
			: b0(_mm_setr_pd(first.b0, second.b0)), b1(_mm_setr_pd(first.b1, second.b1)), b2(_mm_setr_pd(first.b2, second.b2)), a1(_mm_setr_pd(first.a1, second.a1)), a2(_mm_setr_pd(first.a2, second.a2)) {}

		__m128d Run(__m128d input) {
			const __m128d output = _mm_add_pd(_mm_mul_pd(b0, input), z1);
			z1 = _mm_add_pd(_mm_sub_pd(_mm_mul_pd(b1, input), _mm_mul_pd(a1, output)), z2);
			z2 = _mm_sub_pd(_mm_mul_pd(b2, input), _mm_mul_pd(a2, output));
			return output;
		}

		__m128d b0 = _mm_set1_pd(1.0);
		__m128d b1 = _mm_setzero_pd();
		__m128d b2 = _mm_setzero_pd();
		__m128d a1 = _mm_setzero_pd();
		__m128d a2 = _mm_setzero_pd();
		__m128d z1 = _mm_setzero_pd();
		__m128d z2 = _mm_setzero_pd();
	};

	namespace biquad {
		Biquad MakeLowPass(f64 frequency, f64 q, f64 rate);
		Biquad MakeHighPass(f64 frequency, f64 q, f64 rate);
		Biquad MakeBandPass(f64 frequency, f64 q, f64 rate);
		Biquad MakeNotch(f64 frequency, f64 q, f64 rate);
		Biquad MakeBell(f64 frequency, f64 q, f64 gainDb, f64 rate);
		Biquad MakeLowShelf(f64 frequency, f64 q, f64 gainDb, f64 rate);
		Biquad MakeHighShelf(f64 frequency, f64 q, f64 gainDb, f64 rate);

		f64 GetResponseDb(std::span<const Biquad> filters, f64 frequency, f64 rate);
	}
}
