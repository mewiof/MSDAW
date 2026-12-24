#pragma once

#include "Base/Types.h"

#include <memory>
#include <vector>

namespace daw::dsp {
	class SincKernel {
	public:
		static std::shared_ptr<const SincKernel> Get(f64 speed);

		explicit SincKernel(f64 cutoff);

		void Read(const f32* leftIn, const f32* rightIn, usize sourceFrames, f64 position, f64 step, f32* left, f32* right, u32 frames) const;
	private:
		static constexpr u32 kPhases = 256;

		u32 mReach;
		u32 mTaps;
		std::vector<f32> mTable;
	};
}
