#pragma once

#include "App/View.h"
#include "Edit/CurveEdits.h"
#include "Kit/Painter.h"
#include "Screen/CurveView.h"
#include "Screen/TimeView.h"

#include <optional>
#include <string>
#include <vector>

namespace daw {
	class CurveLane final : View, public CommandTarget {
	public:
		CurveLane(Studio& studio, ElementHandle canvas) : View(studio), mCanvas(canvas) {}

		struct Strip {
			ParamRef param;
			CurveView view;
			ui::Rect area;
			f64 step = 0.0;
		};
		bool Describe(const ParamRef& param, const ui::Rect& area, const TimeView& time, f64 step, Strip& out);

		void Draw(Painter& painter, const Strip& strip, const Vec2* mouse);
		std::string GetPlate(const Strip& strip, Vec2 mouse) const;

		void Press(const Strip& strip, Vec2 at, KeyMod mods);
		void Drag(Vec2 at, KeyMod mods, const TimeView& time);
		void Release();
		void Cancel();
		bool IsHeld() const { return mHand != Hand::None; }
		void DoubleClick(const Strip& strip, Vec2 at);
		void OpenMenu(const Strip& strip, Vec2 at);

		bool CanRun(Command command) const override;
		void Run(Command command) override;
	private:
		enum class Hand : u8 {
			None,
			Point,
			Points,
			New,
			Bend,
			Marquee
		};
		const std::vector<CurvePoint>& GetPoints(const ParamRef& param) const;
		CurveHit Hit(const Strip& strip, Vec2 at) const;
		void DrawLine(Painter& painter, const Strip& strip, const std::vector<CurvePoint>& points);
		edits::ValueRange GetRange(const ParamRef& param) const;
		void EnterValue(const Strip& strip, PointID id, bool beat);

		ElementHandle mCanvas;
		struct Known {
			ParamRef param;
			std::optional<ParamSpec> spec;
		};
		std::vector<Known> mKnown;
		f64 mKnownAt = 0.0;

		Hand mHand = Hand::None;
		Strip mStrip;
		Vec2 mFrom;
		f64 mFromBeat = 0.0;
		Vec2 mOffset;
		PointID mGrabbed;
		CurvePoint mStart;
		bool mCollapse = false;
		bool mFalls = false;
		std::vector<PointID> mBefore;
		f64 mMarqueeBeat = 0.0;
		f64 mMadeAt = -1.0;
	};
}
