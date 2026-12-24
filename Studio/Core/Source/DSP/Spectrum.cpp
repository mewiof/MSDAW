#include "DSP/Spectrum.h"

#include "DSP/Math.h"

#include <vector>

namespace daw::dsp::spectrum {
	void TransformPair(FFT& fft, std::span<const f32> left, std::span<const f32> right, const Bins& leftOut, const Bins& rightOut) {
		const usize size = fft.GetSize();
		std::vector<f32> real(size);
		std::vector<f32> imaginary(size);
		for (usize i = 0; i < size; ++i) {
			const f32 window = (f32)(0.5 - 0.5 * std::cos(kTau * (f64)i / (f64)size));
			real[i] = left[i] * window;
			imaginary[i] = right[i] * window;
		}
		fft.Forward(real.data(), imaginary.data());
		const f32 scale = 2.0f / (f32)size;
		for (usize i = 0; i <= size / 2; ++i) {
			const usize mirror = (size - i) & (size - 1);
			leftOut.real[i] = (real[i] + real[mirror]) * scale;
			leftOut.imaginary[i] = (imaginary[i] - imaginary[mirror]) * scale;
			rightOut.real[i] = (imaginary[i] + imaginary[mirror]) * scale;
			rightOut.imaginary[i] = (real[mirror] - real[i]) * scale;
		}
	}

	f64 GetPointFrequency(usize index, usize count, f64 minimum, f64 maximum) {
		return minimum * std::pow(maximum / minimum, ((f64)index + 0.5) / (f64)count);
	}

	void FoldToAxis(const Bins& bins, f64 sampleRate, f64 minimum, f64 maximum, std::span<f32> outDb) {
		const usize half = bins.real.size() - 1;
		const f64 binHz = sampleRate / (f64)(half * 2);
		const auto level = [&](usize bin) { return (f64)std::hypot(bins.real[bin], bins.imaginary[bin]); };
		const auto interpolated = [&](f64 bin) {
			bin = std::clamp(bin, 1.0, (f64)half - 1.0);
			const usize lower = std::min((usize)bin, half - 2);
			return Lerp(level(lower), level(lower + 1), bin - (f64)lower);
		};
		const f64 octaves = std::log(maximum / minimum) / (f64)outDb.size();
		f64 low = minimum / binHz;
		for (usize point = 0; point < outDb.size(); ++point) {
			const f64 high = minimum * std::exp(octaves * (f64)(point + 1)) / binHz;
			f64 highest = std::max(interpolated(low), interpolated(high));
			for (usize bin = std::max<usize>((usize)std::ceil(low), 1); bin < std::min((usize)std::ceil(high), half); ++bin)
				highest = std::max(highest, level(bin));
			outDb[point] = (f32)GainToDb(highest);
			low = high;
		}
	}
}
