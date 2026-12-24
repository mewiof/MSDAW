#pragma once

#include "Base/Types.h"
#include "DSP/FFT.h"

#include <span>

namespace daw::dsp::spectrum {
	struct Bins {
		std::span<f32> real;
		std::span<f32> imaginary;
	};

	void TransformPair(FFT& fft, std::span<const f32> left, std::span<const f32> right, const Bins& leftOut, const Bins& rightOut);

	f64 GetPointFrequency(usize index, usize count, f64 minimum, f64 maximum);

	void FoldToAxis(const Bins& bins, f64 sampleRate, f64 minimum, f64 maximum, std::span<f32> outDb);
}
