#include "DSP/Biquad.h"

#include "DSP/Math.h"

#include <complex>

namespace daw::dsp::biquad {
	namespace {
		struct Corner {
			f64 cosine;
			f64 alpha;

			Corner(f64 frequency, f64 q, f64 rate) {
				const f64 angle = kTau * std::clamp(frequency, 1.0, rate * 0.4975) / rate;
				cosine = std::cos(angle);
				alpha = std::sin(angle) / (2.0 * std::max(q, 0.05));
			}
		};
	}

	static Biquad Normalize(f64 b0, f64 b1, f64 b2, f64 a0, f64 a1, f64 a2) {
		return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
	}

	Biquad MakeLowPass(f64 frequency, f64 q, f64 rate) {
		const Corner c(frequency, q, rate);
		const f64 side = (1.0 - c.cosine) * 0.5;
		return Normalize(side, side * 2.0, side, 1.0 + c.alpha, -2.0 * c.cosine, 1.0 - c.alpha);
	}

	Biquad MakeHighPass(f64 frequency, f64 q, f64 rate) {
		const Corner c(frequency, q, rate);
		const f64 side = (1.0 + c.cosine) * 0.5;
		return Normalize(side, side * -2.0, side, 1.0 + c.alpha, -2.0 * c.cosine, 1.0 - c.alpha);
	}

	Biquad MakeBandPass(f64 frequency, f64 q, f64 rate) {
		const Corner c(frequency, q, rate);
		return Normalize(c.alpha, 0.0, -c.alpha, 1.0 + c.alpha, -2.0 * c.cosine, 1.0 - c.alpha);
	}

	Biquad MakeNotch(f64 frequency, f64 q, f64 rate) {
		const Corner c(frequency, q, rate);
		return Normalize(1.0, -2.0 * c.cosine, 1.0, 1.0 + c.alpha, -2.0 * c.cosine, 1.0 - c.alpha);
	}

	Biquad MakeBell(f64 frequency, f64 q, f64 gainDb, f64 rate) {
		const Corner c(frequency, q, rate);
		const f64 a = DbToGain(gainDb * 0.5);
		return Normalize(1.0 + c.alpha * a, -2.0 * c.cosine, 1.0 - c.alpha * a, 1.0 + c.alpha / a, -2.0 * c.cosine, 1.0 - c.alpha / a);
	}

	Biquad MakeLowShelf(f64 frequency, f64 q, f64 gainDb, f64 rate) {
		const Corner c(frequency, q, rate);
		const f64 a = DbToGain(gainDb * 0.5);
		const f64 slope = 2.0 * std::sqrt(a) * c.alpha;
		return Normalize(
			a * ((a + 1.0) - (a - 1.0) * c.cosine + slope),
			2.0 * a * ((a - 1.0) - (a + 1.0) * c.cosine),
			a * ((a + 1.0) - (a - 1.0) * c.cosine - slope),
			(a + 1.0) + (a - 1.0) * c.cosine + slope,
			-2.0 * ((a - 1.0) + (a + 1.0) * c.cosine),
			(a + 1.0) + (a - 1.0) * c.cosine - slope);
	}

	Biquad MakeHighShelf(f64 frequency, f64 q, f64 gainDb, f64 rate) {
		const Corner c(frequency, q, rate);
		const f64 a = DbToGain(gainDb * 0.5);
		const f64 slope = 2.0 * std::sqrt(a) * c.alpha;
		return Normalize(
			a * ((a + 1.0) + (a - 1.0) * c.cosine + slope),
			-2.0 * a * ((a - 1.0) + (a + 1.0) * c.cosine),
			a * ((a + 1.0) + (a - 1.0) * c.cosine - slope),
			(a + 1.0) - (a - 1.0) * c.cosine + slope,
			2.0 * ((a - 1.0) - (a + 1.0) * c.cosine),
			(a + 1.0) - (a - 1.0) * c.cosine - slope);
	}

	f64 GetResponseDb(std::span<const Biquad> filters, f64 frequency, f64 rate) {
		const std::complex<f64> z1 = std::polar(1.0, -kTau * std::clamp(frequency, 0.0, rate * 0.4999) / rate);
		const std::complex<f64> z2 = z1 * z1;
		f64 level = 1.0;
		for (const Biquad& filter : filters)
			level *= std::abs(filter.b0 + filter.b1 * z1 + filter.b2 * z2) / std::max(std::abs(1.0 + filter.a1 * z1 + filter.a2 * z2), 1e-12);
		return GainToDb(level);
	}
}
