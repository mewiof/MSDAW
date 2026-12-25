#include "Screen/CurveView.h"

#include <algorithm>
#include <cmath>

namespace daw {
	f64 CurveView::ToValue(f64 y) const {
		return params::FromPosition(spec, height > 0.0 ? std::clamp(1.0 - (y - top) / height, 0.0, 1.0) : 0.0);
	}

	bool screen::FindHandle(const std::vector<CurvePoint>& points, const CurveView& view, usize index, f64& x, f64& y) {
		if (index + 1 >= points.size())
			return false;
		const CurvePoint& from = points[index];
		const CurvePoint& to = points[index + 1];
		if (view.ToX(to.beat) - view.ToX(from.beat) <= kMinBendWidth || std::abs(view.ToY(to.value) - view.ToY(from.value)) <= kMinBendRise)
			return false;
		x = (view.ToX(from.beat) + view.ToX(to.beat)) * 0.5;
		y = view.ToY(params::Clamp(view.spec, from.value + (to.value - from.value) * curves::Shape(0.5, from.tension)));
		return true;
	}

	CurveHit screen::HitCurve(const std::vector<CurvePoint>& points, f64 line, const CurveView& view, f64 x, f64 y) {
		CurveHit hit;
		f64 nearest = kCurveReach;
		for (usize i = curves::IndexAfter(points, view.ToBeat(x - kCurveReach - 1.0)); i < points.size() && view.ToX(points[i].beat) <= x + kCurveReach; ++i) {
			const f64 distance = std::hypot(x - view.ToX(points[i].beat), y - view.ToY(points[i].value));
			if (distance <= nearest) {
				nearest = distance;
				hit = {CurveHit::Kind::Point, i};
			}
		}
		// other handles are too far away
		static_assert(kHandleReach * 2.0 < kMinBendWidth);
		f64 handleX = 0.0;
		f64 handleY = 0.0;
		if (const usize after = curves::IndexAfter(points, view.ToBeat(x)); after > 0 && FindHandle(points, view, after - 1, handleX, handleY)) {
			if (std::hypot(x - handleX, y - handleY) < std::min(kHandleReach, nearest))
				return {CurveHit::Kind::Tension, after - 1};
		}
		if (hit.kind == CurveHit::Kind::Point)
			return hit;
		const f64 value = params::Clamp(view.spec, points.empty() ? line : curves::Evaluate(points, view.ToBeat(x)));
		if (std::abs(y - view.ToY(value)) < kCurveReach)
			hit.kind = CurveHit::Kind::Line;
		return hit;
	}
}
