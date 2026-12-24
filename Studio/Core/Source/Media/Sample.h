#pragma once

#include "Base/Types.h"
#include "Media/Peaks.h"

#include <vector>

namespace daw {
	struct Sample {
		std::vector<f32> left;
		std::vector<f32> right;
		u32 rate = 48000;
		PeakPyramid peaks;
		std::vector<u32> onsets;

		u64 GetFrames() const { return left.size(); }
		f64 GetSeconds() const { return (f64)left.size() / rate; }
		const f32* GetLeft() const { return left.data(); }
		const f32* GetRight() const { return right.empty() ? left.data() : right.data(); }
		bool IsStereo() const { return !right.empty(); }
	};
}
