#pragma once

#include "Base/Types.h"
#include "Time/TempoMap.h"

#include <string>
#include <utility>

namespace daw {
	struct GridSetting {
		u32 numerator = 1;
		u32 denominator = 4;
		bool automatic = false;

		bool operator==(const GridSetting&) const = default;
	};

	namespace grid {
		inline constexpr f64 kMinCellPixels = 18.0;

		f64 AdaptiveStep(f64 pixelsPerBeat, const TimeSignature& signature = {}, f64 width = kMinCellPixels);

		f64 Step(const GridSetting& setting, f64 pixelsPerBeat, const TimeSignature& signature = {});

		std::pair<u32, u32> GetFraction(const GridSetting& setting, f64 pixelsPerBeat, const TimeSignature& signature = {});

		f64 Snap(f64 beat, f64 step);
		f64 SnapDown(f64 beat, f64 step);

		enum class Mark : u8 {
			Part,
			Beat,
			Bar
		};
		Mark GetMark(f64 beat, const TimeSignature& signature);

		std::string FormatPosition(f64 beat, const TimeSignature& signature);
		std::string FormatTime(f64 seconds);
	}
}
