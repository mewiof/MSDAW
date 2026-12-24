#pragma once

#include "Base/Types.h"

#include <algorithm>
#include <array>
#include <vector>

namespace daw {
	struct Peak {
		f32 low = 0.0f;
		f32 high = 0.0f;

		void Add(const Peak& other) {
			low = std::min(low, other.low);
			high = std::max(high, other.high);
		}
	};

	class PeakPyramid {
	public:
		void Build(const f32* left, const f32* right, usize frames);

		Peak Get(u32 channel, const f32* samples, f64 from, f64 to) const;
	private:
		static constexpr usize kFirstBin = 64;
		static constexpr usize kStep = 4;

		using Level = std::vector<Peak>;
		std::array<std::vector<Level>, 2> mLevels;
		usize mFrames = 0;
	};
}
