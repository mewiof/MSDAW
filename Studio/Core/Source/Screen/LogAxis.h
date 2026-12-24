#pragma once

#include "Base/Types.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace daw {
	struct LogAxis {
		f64 low = 20.0;
		f64 high = 20000.0;
		f64 start = 0.0;
		f64 length = 1.0;

		f64 ToPosition(f64 value) const { return start + length * std::log(std::max(value, 1e-9) / low) / std::log(high / low); }
		f64 ToValue(f64 position) const { return low * std::pow(high / low, (position - start) / length); }
	};

	struct AxisTick {
		f64 value = 0.0;
		bool main = false;
	};

	namespace screen {
		std::vector<AxisTick> GetTicks(const LogAxis& axis);
		std::string FormatTick(f64 value);
	}
}
