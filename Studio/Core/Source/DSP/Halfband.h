#pragma once

#include "Base/Types.h"

#include <array>

namespace daw::dsp {
	class Halfband {
	public:
		static constexpr u32 kLatency = 15;

		Halfband();
		void Reset();

		void Up(f64 input, f64& first, f64& second);
		f64 Down(f64 first, f64 second);
	private:
		static constexpr u32 kTaps = 16;
		static constexpr u32 kMask = kTaps - 1;

		f64 Filter() const;

		std::array<f64, kTaps / 2> mKernel;
		std::array<f64, kTaps> mFiltered{};
		std::array<f64, kTaps> mDelayed{};
		u32 mWrite = 0;
	};
}
