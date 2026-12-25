#include "Edit/CurveEdits.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace daw::edits {
	using curves::kBeatEpsilon;

	static bool Contains(const PointIDs& ids, PointID id) {
		return std::find(ids.begin(), ids.end(), id) != ids.end();
	}

	static void SortPoints(std::vector<CurvePoint>& points) {
		std::stable_sort(points.begin(), points.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.beat < b.beat; });
	}

	const Curve* FindCurve(const Project& project, const ParamRef& param) {
		const std::vector<Ref<Curve>>* all = find::CurvesOfOwner(project, param.owner);
		return all ? find::CurveByKey(*all, param.key) : nullptr;
	}

	static std::vector<CurvePoint>* EditPoints(Draft& draft, const ParamRef& param) {
		std::vector<Ref<Curve>>* all = draft.EditCurves(param.owner);
		if (!all)
			return nullptr;
		for (Ref<Curve>& curve : *all) {
			if (curve->key == param.key)
				return &Draft::Own(curve).points;
		}
		auto curve = std::make_shared<Curve>();
		curve->key = param.key;
		curve->name = param.name;
		all->push_back(curve);
		return &curve->points;
	}

	static void DropEmptyCurve(Draft& draft, const ParamRef& param) {
		const Curve* curve = FindCurve(draft.Get(), param);
		if (curve && curve->points.empty())
			std::erase_if(*draft.EditCurves(param.owner), [&](const Ref<Curve>& entry) { return entry->key == param.key; });
	}

	PointID AddPoint(Draft& draft, const ParamRef& param, f64 beat, f64 value, f32 tension) {
		std::vector<CurvePoint>* points = EditPoints(draft, param);
		if (!points)
			return {};
		beat = std::max(beat, 0.0);
		std::erase_if(*points, [&](const CurvePoint& point) { return std::abs(point.beat - beat) <= kBeatEpsilon; });
		const CurvePoint point = {PointID::New(), beat, value, tension};
		points->insert(points->begin() + (i64)curves::IndexAfter(*points, beat), point);
		return point.id;
	}

	void DeletePoints(Draft& draft, const ParamRef& param, const PointIDs& ids) {
		if (!FindCurve(draft.Get(), param))
			return;
		std::erase_if(*EditPoints(draft, param), [&](const CurvePoint& point) { return Contains(ids, point.id); });
		DropEmptyCurve(draft, param);
	}

	void ClearCurve(Draft& draft, const ParamRef& param) {
		if (!FindCurve(draft.Get(), param))
			return;
		EditPoints(draft, param)->clear();
		DropEmptyCurve(draft, param);
	}

	static bool IsPassed(const std::vector<f64>& starts, f64 beats, f64 beat) {
		// a point on the start beat stays (other side of a step)
		const f64 first = beats > 0.0 ? beat - beats - kBeatEpsilon : beat + kBeatEpsilon;
		const f64 last = beats > 0.0 ? beat - kBeatEpsilon : beat - beats + kBeatEpsilon;
		const auto start = std::lower_bound(starts.begin(), starts.end(), first);
		return start != starts.end() && *start <= last;
	}

	void MovePoints(Draft& draft, const ParamRef& param, const PointIDs& ids, f64 beats, f64 value, ValueRange range) {
		const Curve* curve = FindCurve(draft.Get(), param);
		if (!curve)
			return;
		const std::unordered_set<PointID> moving(ids.begin(), ids.end());
		std::vector<f64> starts;
		for (const CurvePoint& point : curve->points) {
			if (moving.contains(point.id))
				starts.push_back(point.beat);
		}
		if (starts.empty())
			return;
		beats = std::max(beats, -starts.front());
		if (beats == 0.0 && value == 0.0)
			return;
		std::vector<CurvePoint>& points = *EditPoints(draft, param);
		if (beats != 0.0)
			std::erase_if(points, [&](const CurvePoint& point) { return !moving.contains(point.id) && IsPassed(starts, beats, point.beat); });
		for (CurvePoint& point : points) {
			if (moving.contains(point.id)) {
				point.beat += beats;
				point.value = std::clamp(point.value + value, range.minimum, range.maximum);
			}
		}
		SortPoints(points);
	}

	void SetPoint(Draft& draft, const ParamRef& param, PointID id, f64 beat, f64 value) {
		if (!FindCurve(draft.Get(), param))
			return;
		std::vector<CurvePoint>& points = *EditPoints(draft, param);
		beat = std::max(beat, 0.0);
		std::erase_if(points, [&](const CurvePoint& point) { return point.id != id && std::abs(point.beat - beat) <= kBeatEpsilon; });
		for (CurvePoint& point : points) {
			if (point.id == id) {
				point.beat = beat;
				point.value = value;
			}
		}
		SortPoints(points);
	}

	void SetTension(Draft& draft, const ParamRef& param, PointID id, f32 tension) {
		if (!FindCurve(draft.Get(), param))
			return;
		for (CurvePoint& point : *EditPoints(draft, param)) {
			if (point.id == id)
				point.tension = std::clamp(tension, -curves::kMaxTension, curves::kMaxTension);
		}
	}

	std::vector<CurvePoint> CopyPoints(const Curve& curve, const PointIDs& ids) {
		std::vector<CurvePoint> copies;
		for (const CurvePoint& point : curve.points) {
			if (Contains(ids, point.id))
				copies.push_back(point);
		}
		const f64 first = copies.empty() ? 0.0 : copies.front().beat;
		for (CurvePoint& point : copies)
			point.beat -= first;
		return copies;
	}

	PointIDs PastePoints(Draft& draft, const ParamRef& param, const std::vector<CurvePoint>& source, f64 beat, ValueRange range) {
		if (source.empty())
			return {};
		std::vector<CurvePoint>* points = EditPoints(draft, param);
		if (!points)
			return {};
		beat = std::max(beat, 0.0);
		const f64 end = beat + source.back().beat;
		std::erase_if(*points, [&](const CurvePoint& point) { return point.beat >= beat - kBeatEpsilon && point.beat <= end + kBeatEpsilon; });
		PointIDs pasted;
		for (CurvePoint point : source) {
			point.id = PointID::New();
			point.beat += beat;
			point.value = std::clamp(point.value, range.minimum, range.maximum);
			points->push_back(point);
			pasted.push_back(point.id);
		}
		SortPoints(*points);
		return pasted;
	}

	PointIDs DuplicatePoints(Draft& draft, const ParamRef& param, const PointIDs& ids, f64 step) {
		const Curve* curve = FindCurve(draft.Get(), param);
		if (!curve)
			return {};
		const std::vector<CurvePoint> copies = CopyPoints(*curve, ids);
		if (copies.empty())
			return {};
		f64 first = 0.0;
		for (const CurvePoint& point : curve->points) {
			if (Contains(ids, point.id)) {
				first = point.beat;
				break;
			}
		}
		f64 span = copies.back().beat;
		if (span < kBeatEpsilon)
			span = step > 0.0 ? step : 1.0;
		return PastePoints(draft, param, copies, first + span, {-INFINITY, INFINITY});
	}

	void FlipValues(Draft& draft, const ParamRef& param, const PointIDs& ids) {
		if (!FindCurve(draft.Get(), param))
			return;
		std::vector<CurvePoint>& points = *EditPoints(draft, param);
		f64 lowest = INFINITY;
		f64 highest = -INFINITY;
		for (const CurvePoint& point : points) {
			if (Contains(ids, point.id)) {
				lowest = std::min(lowest, point.value);
				highest = std::max(highest, point.value);
			}
		}
		for (CurvePoint& point : points) {
			if (Contains(ids, point.id))
				point.value = lowest + highest - point.value;
		}
	}

	void FlipBeats(Draft& draft, const ParamRef& param, const PointIDs& ids) {
		if (!FindCurve(draft.Get(), param))
			return;
		std::vector<CurvePoint>& points = *EditPoints(draft, param);
		std::vector<CurvePoint*> selected;
		for (CurvePoint& point : points) {
			if (Contains(ids, point.id))
				selected.push_back(&point);
		}
		if (selected.size() < 2)
			return;
		const f64 first = selected.front()->beat;
		const f64 last = selected.back()->beat;
		std::vector<f32> tensions(selected.size());
		for (usize i = 0; i + 1 < selected.size(); ++i)
			tensions[i + 1] = -selected[i]->tension;
		tensions[0] = selected.back()->tension;
		for (usize i = 0; i < selected.size(); ++i) {
			selected[i]->beat = first + last - selected[i]->beat;
			selected[i]->tension = tensions[i];
		}
		SortPoints(points);
	}
}
