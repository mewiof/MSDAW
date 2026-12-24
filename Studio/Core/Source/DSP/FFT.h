#pragma once

#include "Base/Types.h"

#include <vector>

namespace daw::dsp {
	class FFT {
	public:
		explicit FFT(usize size);

		usize GetSize() const { return mSize; }
		void Forward(f32* real, f32* imaginary);
		void Inverse(f32* real, f32* imaginary) { Forward(imaginary, real); }
	private:
		usize mSize;
		std::vector<f32> mCosine;
		std::vector<f32> mSine;
		std::vector<f32> mScratch[2];
	};
}
