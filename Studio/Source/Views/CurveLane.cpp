#include "Views/CurveLane.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kPoint = 4.0f;
		constexpr f32 kPadding = 11.0f;
		constexpr f32 kThreshold = 3.0f;
		constexpr f32 kBendTravel = 100.0f;
		constexpr f64 kDoubleClick = 0.6;
		constexpr f64 kKnownSeconds = 0.25;
	}

	bool CurveLane::Describe(const ParamRef& param, const ui::Rect& area, const TimeView& time, f64 step, Strip& out) {
		// plugins can change their parameters
		if (mStudio.GetSeconds() - mKnownAt > kKnownSeconds) {
			mKnownAt = mStudio.GetSeconds();
			mKnown.clear();
		}
		auto known = std::ranges::find(mKnown, param, &Known::param);
		if (known == mKnown.end()) {
			mKnown.push_back({param, mSession.GetControls().GetSpec(param)});
			known = mKnown.end() - 1;
		}
		if (!known->spec)
			return false;
		out.param = param;
		out.area = area;
		out.step = step;
		out.view = {*known->spec, time.beat, time.pixelsPerBeat, area.y + kPadding, area.h - kPadding * 2.0f};
		return true;
	}

	const std::vector<CurvePoint>& CurveLane::GetPoints(const ParamRef& param) const {
		static const std::vector<CurvePoint> kNone;
		const Curve* curve = edits::FindCurve(mDocument.Get(), param);
		return curve ? curve->points : kNone;
	}

	CurveHit CurveLane::Hit(const Strip& strip, Vec2 at) const {
		return screen::HitCurve(GetPoints(strip.param), mSession.GetControls().GetValue(strip.param), strip.view, at.x, at.y);
	}

	edits::ValueRange CurveLane::GetRange(const ParamRef& param) const {
		const std::optional<ParamSpec> spec = mSession.GetControls().GetSpec(param);
		return spec ? edits::ValueRange{spec->minimum, spec->maximum} : edits::ValueRange{};
	}

	void CurveLane::DrawLine(Painter& painter, const Strip& strip, const std::vector<CurvePoint>& points) {
		constexpr f32 kWidth = 1.5f;
		constexpr f64 kSample = 3.0;
		const CurveView& view = strip.view;
		const f64 right = strip.area.x + strip.area.w;
		const f64 firstX = view.ToX(points.front().beat);
		const f64 lastX = view.ToX(points.back().beat);
		if (firstX > 0.0)
			painter.Line(Vec2(0.0f, (f32)view.ToY(points.front().value)), Vec2((f32)std::min(firstX, right), (f32)view.ToY(points.front().value)), kWidth, theme::kCurveLine);
		if (lastX < right)
			painter.Line(Vec2((f32)std::max(lastX, 0.0), (f32)view.ToY(points.back().value)), Vec2((f32)right, (f32)view.ToY(points.back().value)), kWidth, theme::kCurveLine);

		std::vector<Vec2> line;
		for (usize i = 0; i + 1 < points.size(); ++i) {
			const CurvePoint& from = points[i];
			const CurvePoint& to = points[i + 1];
			const f64 x0 = view.ToX(from.beat);
			const f64 x1 = view.ToX(to.beat);
			if (x1 < 0.0 || x0 > right)
				continue;
			const bool straight = from.value == to.value || (std::abs(from.tension) <= 0.001f && !view.spec.logarithmic && !view.spec.IsStepped());
			line.clear();
			const f64 start = std::max(x0, 0.0);
			const f64 end = std::min(x1, right);
			const f64 step = straight ? end - start : kSample;
			for (f64 x = start; x < end; x += std::max(step, 0.5)) {
				const f64 at = x1 > x0 ? (x - x0) / (x1 - x0) : 1.0;
				line.push_back(Vec2((f32)x, (f32)view.ToY(params::Clamp(view.spec, from.value + (to.value - from.value) * curves::Shape(at, from.tension)))));
			}
			const f64 at = x1 > x0 ? (end - x0) / (x1 - x0) : 1.0;
			line.push_back(Vec2((f32)end, (f32)view.ToY(params::Clamp(view.spec, from.value + (to.value - from.value) * curves::Shape(at, from.tension)))));
			if (line.size() == 1)
				line.insert(line.begin(), Vec2((f32)end, (f32)view.ToY(from.value)));
			painter.Lines(line, kWidth, theme::kCurveLine);
		}
	}

	void CurveLane::Draw(Painter& painter, const Strip& strip, const Vec2* mouse) {
		const CurveView& view = strip.view;
		const std::vector<CurvePoint>& points = GetPoints(strip.param);
		const bool held = IsHeld() && mStrip.param == strip.param;
		const f64 rest = mSession.GetControls().GetValue(strip.param);
		if (held && mHand == Hand::Marquee) {
			const f32 from = (f32)std::clamp(view.ToX(std::min(mFromBeat, mMarqueeBeat)), -10.0, 100000.0);
			const f32 to = std::max((f32)std::clamp(view.ToX(std::max(mFromBeat, mMarqueeBeat)), -10.0, 100000.0), from + 1.0f);
			painter.Fill({from, strip.area.y, to - from, strip.area.h}, theme::kSelectionFill);
			painter.Frame({from, strip.area.y, to - from, strip.area.h}, theme::kSelectionStroke);
		}
		if (points.empty())
			painter.Dashes((f32)view.ToY(rest), strip.area.x, strip.area.x + strip.area.w, 8.0f, 8.0f, 1.5f, WithAlpha(theme::kCurveLine, 0.5f));
		else
			DrawLine(painter, strip, points);

		const CurveHit hit = mouse && !held ? Hit(strip, *mouse) : CurveHit();
		for (usize i = 0; i < points.size(); ++i) {
			const f32 x = (f32)std::clamp(view.ToX(points[i].beat), -100.0, 100000.0);
			f64 handleX = 0.0;
			f64 handleY = 0.0;
			if ((mouse || (held && mHand == Hand::Bend)) && screen::FindHandle(points, view, i, handleX, handleY) && handleX > 0.0 && handleX < strip.area.w) {
				const bool lit = (hit.kind == CurveHit::Kind::Tension && hit.index == i) || (held && mHand == Hand::Bend && mGrabbed == points[i].id);
				painter.Disc((f32)handleX, (f32)handleY, 3.0f, lit ? theme::kText : theme::kCurveHandle);
				if (lit)
					painter.Ring((f32)handleX, (f32)handleY, 6.0f, 1.0f, theme::kCurveHandle);
			}
			if (x < -kPoint * 2.0f || x > strip.area.w + kPoint * 2.0f)
				continue;
			const f32 y = (f32)view.ToY(points[i].value);
			const bool selected = mWorkspace.curve == strip.param && mWorkspace.points.Contains(points[i].id);
			const bool lit = hit.kind == CurveHit::Kind::Point && hit.index == i;
			painter.Disc(x, y, held && mGrabbed == points[i].id ? kPoint + 1.5f : kPoint, selected ? theme::kText : theme::kCurvePoint);
			if (selected || lit)
				painter.Ring(x, y, kPoint + 3.0f, 1.0f, selected ? theme::kText : theme::kCurvePoint);
		}
		if (hit.kind == CurveHit::Kind::Line) {
			const f64 beat = HasFlag(GetContext().GetPointerMods(), KeyMod::Shift) ? view.ToBeat(mouse->x) : grid::Snap(view.ToBeat(mouse->x), strip.step);
			const f64 value = params::Clamp(view.spec, points.empty() ? rest : curves::Evaluate(points, beat));
			painter.Disc((f32)view.ToX(beat), (f32)view.ToY(value), kPoint, WithAlpha(theme::kCurvePoint, 0.5f));
		}
	}

	std::string CurveLane::GetPlate(const Strip& strip, Vec2 mouse) const {
		const std::vector<CurvePoint>& points = GetPoints(strip.param);
		const CurvePoint* shown = nullptr;
		if (IsHeld()) {
			if (mHand == Hand::Points || mHand == Hand::New || mHand == Hand::Point) {
				const auto point = std::ranges::find(points, mGrabbed, &CurvePoint::id);
				shown = point == points.end() ? nullptr : &*point;
			}
		} else if (const CurveHit hit = Hit(strip, mouse); hit.kind == CurveHit::Kind::Point) {
			shown = &points[hit.index];
		}
		return shown ? std::format("{}   {}", mSession.GetControls().Format(strip.param, shown->value), grid::FormatPosition(shown->beat, mDocument.Get().signature)) : std::string();
	}

	void CurveLane::Press(const Strip& strip, Vec2 at, KeyMod mods) {
		const std::vector<CurvePoint>& points = GetPoints(strip.param);
		const CurveHit hit = Hit(strip, at);
		mWorkspace.area = Area::Automation;
		mStrip = strip;
		mFrom = at;
		mCollapse = false;
		mBefore = mWorkspace.curve == strip.param ? mWorkspace.points.Get() : std::vector<PointID>();
		const bool ctrl = HasFlag(mods, KeyMod::Ctrl);
		const bool shift = HasFlag(mods, KeyMod::Shift);
		switch (hit.kind) {
		case CurveHit::Kind::Point: {
			mStart = points[hit.index];
			mGrabbed = mStart.id;
			mOffset = Vec2((f32)strip.view.ToX(mStart.beat) - at.x, (f32)strip.view.ToY(mStart.value) - at.y);
			mHand = Hand::Point;
			const bool selected = std::ranges::find(mBefore, mGrabbed) != mBefore.end();
			if (ctrl && selected) {
				std::erase(mBefore, mGrabbed);
				mWorkspace.SelectPoints(strip.param, mBefore);
				mHand = Hand::None;
			} else if (ctrl || shift) {
				mBefore.push_back(mGrabbed);
				mWorkspace.SelectPoints(strip.param, mBefore, mGrabbed);
			} else if (!selected) {
				mWorkspace.SelectPoints(strip.param, {mGrabbed});
			} else {
				mWorkspace.points.Focus(mGrabbed);
				mCollapse = true;
			}
			break;
		}
		case CurveHit::Kind::Tension:
			mStart = points[hit.index];
			mGrabbed = mStart.id;
			mFalls = strip.view.ToY(points[hit.index + 1].value) > strip.view.ToY(mStart.value);
			mHand = Hand::Bend;
			break;
		case CurveHit::Kind::Line: {
			const f64 beat = strip.view.ToBeat(at.x);
			const f64 value = params::Clamp(strip.view.spec, points.empty() ? mSession.GetControls().GetValue(strip.param) : curves::Evaluate(points, beat));
			mOffset = Vec2(0.0f, (f32)strip.view.ToY(value) - at.y);
			mHand = Hand::New;
			mMadeAt = mStudio.GetSeconds();
			Drag(at, mods, {strip.view.beat, strip.view.pixelsPerBeat});
			break;
		}
		case CurveHit::Kind::None:
			if (!ctrl && !shift)
				mBefore.clear();
			mHand = Hand::Marquee;
			mFromBeat = shift ? strip.view.ToBeat(at.x) : grid::Snap(strip.view.ToBeat(at.x), strip.step);
			mMarqueeBeat = mFromBeat;
			mWorkspace.SelectPoints(strip.param, mBefore);
			break;
		}
	}

	void CurveLane::Drag(Vec2 at, KeyMod mods, const TimeView& time) {
		mStrip.view.beat = time.beat;
		mStrip.view.pixelsPerBeat = time.pixelsPerBeat;
		const CurveView& view = mStrip.view;
		const Vec2 target = at + mOffset;
		const f64 step = HasFlag(mods, KeyMod::Shift) ? 0.0 : mStrip.step;
		switch (mHand) {
		case Hand::Point:
			if (std::hypot(at.x - mFrom.x, at.y - mFrom.y) < kThreshold)
				return;
			mHand = Hand::Points;
			[[fallthrough]];
		case Hand::Points: {
			const f64 beats = grid::Snap(view.ToBeat(target.x), step) - mStart.beat;
			const f64 value = view.ToValue(target.y) - mStart.value;
			mDocument.Drag(this, "Move Points", [&](Draft& draft) { edits::MovePoints(draft, mStrip.param, mWorkspace.points.Get(), beats, value, {view.spec.minimum, view.spec.maximum}); });
			break;
		}
		case Hand::New: {
			const f64 beat = grid::Snap(view.ToBeat(at.x), step);
			mGrabbed = mDocument.Drag(this, "Add Point", [&](Draft& draft) { return edits::AddPoint(draft, mStrip.param, beat, view.ToValue(target.y)); });
			mWorkspace.SelectPoints(mStrip.param, {mGrabbed});
			break;
		}
		case Hand::Bend: {
			const f32 way = (at.y - mFrom.y) / kBendTravel * (mFalls ? 1.0f : -1.0f);
			mDocument.Drag(this, "Bend Curve", [&](Draft& draft) { edits::SetTension(draft, mStrip.param, mGrabbed, mStart.tension + way); });
			break;
		}
		case Hand::Marquee: {
			mMarqueeBeat = grid::Snap(view.ToBeat(at.x), step);
			const f64 from = std::min(mFromBeat, mMarqueeBeat) - curves::kBeatEpsilon;
			const f64 to = std::max(mFromBeat, mMarqueeBeat) + curves::kBeatEpsilon;
			std::vector<PointID> ids = mBefore;
			for (const CurvePoint& point : GetPoints(mStrip.param)) {
				if (mFromBeat != mMarqueeBeat && point.beat >= from && point.beat <= to)
					ids.push_back(point.id);
			}
			mWorkspace.SelectPoints(mStrip.param, std::move(ids));
			break;
		}
		case Hand::None:
			break;
		}
	}

	void CurveLane::Release() {
		if (mHand == Hand::Point && mCollapse)
			mWorkspace.SelectPoints(mStrip.param, {mGrabbed});
		if (mDocument.GetDragOwner() == this)
			mDocument.EndDrag();
		mHand = Hand::None;
	}

	void CurveLane::Cancel() {
		if (mDocument.GetDragOwner() == this)
			mDocument.CancelDrag();
		mHand = Hand::None;
	}

	void CurveLane::DoubleClick(const Strip& strip, Vec2 at) {
		const CurveHit hit = Hit(strip, at);
		if (hit.kind == CurveHit::Kind::Point) {
			if (mStudio.GetSeconds() - mMadeAt < kDoubleClick)
				return;
			mDocument.Apply("Delete Point", [&](Draft& draft) { edits::DeletePoints(draft, strip.param, {GetPoints(strip.param)[hit.index].id}); });
		} else if (hit.kind == CurveHit::Kind::Tension) {
			mDocument.Apply("Straighten Curve", [&](Draft& draft) { edits::SetTension(draft, strip.param, GetPoints(strip.param)[hit.index].id, 0.0f); });
		} else if (hit.kind == CurveHit::Kind::None) {
			const f64 beat = grid::Snap(strip.view.ToBeat(at.x), strip.step);
			const PointID id = mDocument.Apply("Add Point", [&](Draft& draft) { return edits::AddPoint(draft, strip.param, beat, strip.view.ToValue(at.y)); });
			mWorkspace.SelectPoints(strip.param, {id});
		}
	}

	void CurveLane::EnterValue(const Strip& strip, PointID id, bool beat) {
		const std::vector<CurvePoint>& points = GetPoints(strip.param);
		const auto point = std::ranges::find(points, id, &CurvePoint::id);
		if (point == points.end())
			return;
		constexpr f32 kWidth = 90.0f;
		const f32 x = std::clamp((f32)strip.view.ToX(point->beat) + 8.0f, 0.0f, std::max(strip.area.w - kWidth, 0.0f));
		const f32 y = std::clamp((f32)strip.view.ToY(point->value) - 10.0f, strip.area.y, strip.area.y + strip.area.h - theme::kControlHeight);
		const std::string text = beat ? std::format("{:g}", point->beat) : mSession.GetControls().Format(strip.param, point->value);
		mStudio.GetEntry().Open(mCanvas, {x, y, kWidth, theme::kControlHeight}, text, mLife.Guard([this, param = strip.param, id, beat](std::string_view typed) {
			const std::vector<CurvePoint>& now = GetPoints(param);
			const auto it = std::ranges::find(now, id, &CurvePoint::id);
			if (it == now.end())
				return;
			ParamSpec number;
			number.maximum = 1e6;
			f64 value = 0.0;
			const bool good = beat ? params::Parse(number, typed, value) : false;
			const std::optional<f64> typedValue = beat ? (good ? std::optional(value) : std::nullopt) : mSession.GetControls().Parse(param, std::string(typed));
			if (!typedValue) {
				mStudio.Say(std::format("\"{}\" isn't a valid value", typed));
				return;
			}
			const edits::ValueRange range = GetRange(param);
			const f64 newBeat = beat ? std::max(*typedValue, 0.0) : it->beat;
			const f64 newValue = beat ? it->value : std::clamp(*typedValue, range.minimum, range.maximum);
			mDocument.Apply("Move Point", [&](Draft& draft) { edits::SetPoint(draft, param, id, newBeat, newValue); });
		}));
	}

	void CurveLane::OpenMenu(const Strip& strip, Vec2 at) {
		const std::vector<CurvePoint>& points = GetPoints(strip.param);
		const CurveHit hit = Hit(strip, at);
		mWorkspace.area = Area::Automation;
		std::vector<ui::Widgets::MenuItem> items;
		const auto add = [&](std::string label, bool separated, std::function<void()> select) {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.separatorBefore = separated;
			item.onSelect = std::move(select);
			items.push_back(std::move(item));
		};
		if (hit.kind == CurveHit::Kind::Tension) {
			add("Straighten", false, [this, param = strip.param, id = points[hit.index].id] {
				mDocument.Apply("Straighten Curve", [&](Draft& draft) { edits::SetTension(draft, param, id, 0.0f); });
			});
			mStudio.OpenMenu(mLife, std::move(items));
			return;
		}
		if (hit.kind == CurveHit::Kind::Point) {
			const PointID id = points[hit.index].id;
			if (mWorkspace.curve != strip.param || !mWorkspace.points.Contains(id))
				mWorkspace.SelectPoints(strip.param, {id});
			add("Enter Value...", false, [this, strip, id] { EnterValue(strip, id, false); });
			add("Enter Beat...", false, [this, strip, id] { EnterValue(strip, id, true); });
		} else if (mWorkspace.curve != strip.param) {
			mWorkspace.SelectPoints(strip.param, {});
		}
		for (const Command command : {Command::Cut, Command::Copy, Command::Paste, Command::Duplicate, Command::Delete, Command::SelectAll})
			items.push_back(mStudio.MakeItem(command, command == Command::Cut || command == Command::SelectAll));
		if (mWorkspace.points.GetCount() > 1) {
			add("Flip Values", true, [this] {
				mDocument.Apply("Flip Values", [&](Draft& draft) { edits::FlipValues(draft, mWorkspace.curve, mWorkspace.points.Get()); });
			});
			add("Flip in Time", false, [this] {
				mDocument.Apply("Flip in Time", [&](Draft& draft) { edits::FlipBeats(draft, mWorkspace.curve, mWorkspace.points.Get()); });
			});
		}
		if (!points.empty())
			add("Delete All Automation Here", true, [this, param = strip.param] {
				mDocument.Apply("Delete Automation", [&](Draft& draft) { edits::ClearCurve(draft, param); });
			});
		mStudio.OpenMenu(mLife, std::move(items));
	}

	bool CurveLane::CanRun(Command command) const {
		const bool selected = !mWorkspace.points.IsEmpty();
		switch (command) {
		case Command::Cut:
		case Command::Copy:
		case Command::Duplicate:
		case Command::Delete:
			return selected;
		case Command::Cancel:
			return selected || IsHeld();
		case Command::Paste:
			return !mWorkspace.copiedPoints.empty() && mWorkspace.curve.owner;
		case Command::SelectAll:
			return !GetPoints(mWorkspace.curve).empty();
		default:
			return false;
		}
	}

	void CurveLane::Run(Command command) {
		const ParamRef param = mWorkspace.curve;
		const std::vector<PointID> ids = mWorkspace.points.Get();
		const auto copy = [&] {
			if (const Curve* curve = edits::FindCurve(mDocument.Get(), param))
				mWorkspace.copiedPoints = edits::CopyPoints(*curve, ids);
		};
		switch (command) {
		case Command::Cut:
			copy();
			mDocument.Apply("Cut Points", [&](Draft& draft) { edits::DeletePoints(draft, param, ids); });
			break;
		case Command::Copy:
			copy();
			break;
		case Command::Delete:
			mDocument.Apply("Delete Points", [&](Draft& draft) { edits::DeletePoints(draft, param, ids); });
			break;
		case Command::Duplicate:
			mWorkspace.SelectPoints(param, mDocument.Apply("Duplicate Points", [&](Draft& draft) { return edits::DuplicatePoints(draft, param, ids, mStudio.GetStep()); }));
			break;
		case Command::Paste: {
			f64 beat = grid::Snap(mEngine.GetBeat(), mStudio.GetStep());
			for (const CurvePoint& point : GetPoints(param)) {
				if (mWorkspace.points.Contains(point.id))
					beat = point.beat;
			}
			mWorkspace.SelectPoints(param, mDocument.Apply("Paste Points", [&](Draft& draft) { return edits::PastePoints(draft, param, mWorkspace.copiedPoints, beat, GetRange(param)); }));
			break;
		}
		case Command::SelectAll: {
			std::vector<PointID> all;
			for (const CurvePoint& point : GetPoints(param))
				all.push_back(point.id);
			mWorkspace.SelectPoints(param, std::move(all));
			break;
		}
		case Command::Cancel:
			if (IsHeld())
				Cancel();
			else
				mWorkspace.points.Clear();
			break;
		default:
			break;
		}
	}
}
