#pragma once

#include "Model/Curve.h"
#include "Model/Param.h"

#include <vector>

namespace daw {
	struct CurveView {
		ParamSpec spec;
		f64 beat = 0.0;
		f64 pixelsPerBeat = 60.0;
		f64 top = 0.0;
		f64 height = 40.0;

		f64 ToX(f64 at) const { return (at - beat) * pixelsPerBeat; }
		f64 ToBeat(f64 x) const { return beat + x / pixelsPerBeat; }
		f64 ToY(f64 value) const { return top + (1.0 - params::ToPosition(spec, value)) * height; }
		f64 ToValue(f64 y) const;
	};

	struct CurveHit {
		enum class Kind : u8 {
			None,
			Point,
			Tension,
			Line
		};
		Kind kind = Kind::None;
		usize index = 0;
	};

	namespace screen {
		inline constexpr f64 kCurveReach = 15.0;
		inline constexpr f64 kHandleReach = 6.0;
		inline constexpr f64 kMinBendWidth = 14.0;
		inline constexpr f64 kMinBendRise = 3.0;

		bool FindHandle(const std::vector<CurvePoint>& points, const CurveView& view, usize index, f64& x, f64& y);
		CurveHit HitCurve(const std::vector<CurvePoint>& points, f64 line, const CurveView& view, f64 x, f64 y);
	}
}
