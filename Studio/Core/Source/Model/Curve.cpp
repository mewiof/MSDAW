#include "Model/Curve.h"

#include <algorithm>
#include <cmath>

namespace daw::curves {
	f64 Shape(f64 position, f32 tension) {
		position = std::clamp(position, 0.0, 1.0);
		const f64 clamped = std::clamp(tension, -kMaxTension, kMaxTension);
		if (std::abs(clamped) <= 0.001)
			return position;
		const f64 exponent = std::pow(10.0, std::abs(clamped));
		return clamped > 0.0 ? 1.0 - std::pow(1.0 - position, exponent) : std::pow(position, exponent);
	}

	usize IndexAfter(const std::vector<CurvePoint>& points, f64 beat) {
		return (usize)(std::upper_bound(points.begin(), points.end(), beat, [](f64 at, const CurvePoint& point) { return at < point.beat; }) - points.begin());
	}

	f64 Evaluate(const std::vector<CurvePoint>& points, f64 beat) {
		const usize after = IndexAfter(points, beat);
		if (after == 0)
			return points.front().value;
		if (after == points.size())
			return points.back().value;
		const CurvePoint& from = points[after - 1];
		const CurvePoint& to = points[after];
		return from.value + Shape((beat - from.beat) / (to.beat - from.beat), from.tension) * (to.value - from.value);
	}
}
