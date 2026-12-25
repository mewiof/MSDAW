#pragma once

#include "Base/Types.h"

#include <algorithm>
#include <cmath>

namespace daw::edits {
	inline f64 LimitResize(f64 length, f64 change, f64 step, f64 shortest) {
		const f64 missing = shortest - length - change;
		if (missing <= 0.0)
			return change;
		// back in whole steps, the edge stays on the grid
		return std::min(change + (step > shortest ? std::ceil(missing / step) * step : missing), 0.0);
	}
}
