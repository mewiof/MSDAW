#pragma once

#include "Edit/Draft.h"

#include <vector>

namespace daw::edits {
	using PointIDs = std::vector<PointID>;

	const Curve* FindCurve(const Project& project, const ParamRef& param);

	PointID AddPoint(Draft& draft, const ParamRef& param, f64 beat, f64 value, f32 tension = 0.0f);
	void DeletePoints(Draft& draft, const ParamRef& param, const PointIDs& ids);
	void ClearCurve(Draft& draft, const ParamRef& param);

	struct ValueRange {
		f64 minimum = 0.0;
		f64 maximum = 1.0;
	};

	void MovePoints(Draft& draft, const ParamRef& param, const PointIDs& ids, f64 beats, f64 value, ValueRange range);
	void SetPoint(Draft& draft, const ParamRef& param, PointID id, f64 beat, f64 value);
	void SetTension(Draft& draft, const ParamRef& param, PointID id, f32 tension);

	std::vector<CurvePoint> CopyPoints(const Curve& curve, const PointIDs& ids);
	PointIDs PastePoints(Draft& draft, const ParamRef& param, const std::vector<CurvePoint>& points, f64 beat, ValueRange range);
	PointIDs DuplicatePoints(Draft& draft, const ParamRef& param, const PointIDs& ids, f64 step);

	void FlipValues(Draft& draft, const ParamRef& param, const PointIDs& ids);
	void FlipBeats(Draft& draft, const ParamRef& param, const PointIDs& ids);
}
