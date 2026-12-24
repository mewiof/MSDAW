#pragma once

#include "Base/ID.h"
#include "Base/Types.h"

#include <string>
#include <vector>

namespace daw {
	using ParamKey = u32;

	inline constexpr ParamKey kUnresolvedParam = 0xFFFFFFFF;

	struct CurvePoint {
		PointID id;
		f64 beat = 0.0;
		f64 value = 0.0;
		f32 tension = 0.0f;
	};

	struct Curve {
		ParamKey key = 0;
		std::string name;
		std::vector<CurvePoint> points;
	};

	namespace curves {
		inline constexpr f64 kBeatEpsilon = 0.0001;
		inline constexpr f32 kMaxTension = 0.99f;

		f64 Shape(f64 position, f32 tension);

		f64 Evaluate(const std::vector<CurvePoint>& points, f64 beat);

		usize IndexAfter(const std::vector<CurvePoint>& points, f64 beat);
	}
}
