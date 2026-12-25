#pragma once

#include "App/View.h"
#include "Kit/Canvas.h"
#include "Screen/TimeView.h"

namespace daw {
	class TimeCanvas : public Canvas, protected View {
	public:
		void Zoom(f32 x, f64 factor);
	protected:
		struct Settings {
			f32 left = 0.0f;
			f32 right = 0.0f;
			f64 farthest = 10.0;
			f64 nearest = 5000.0;
		};

		TimeCanvas(Studio& studio, ElementHandle parent, std::string_view classes, const Settings& settings) : Canvas(studio.GetKit(), parent, classes), View(studio), mSettings(settings) {}

		virtual const TimeView& GetTime() const = 0;
		virtual void SetTime(const TimeView& time) = 0;
		virtual f64 GetEnd() const = 0;
		virtual void ScrollDown(f32 distance) = 0;
		virtual bool IsCarrying() const = 0;
		virtual void MoveHand(Vec2 at) = 0;

		f32 ToX(f64 beat) const { return mSettings.left + (f32)std::clamp(GetTime().ToX(beat), -100000.0, 100000.0); }
		f64 ToBeat(f32 x) const { return std::max(GetTime().ToBeat(x - mSettings.left), 0.0); }
		f64 GetTimeWidth() const { return std::max(GetWidth() - mSettings.left - mSettings.right, 1.0f); }
		f64 GetShown() const { return GetTimeWidth() / GetTime().pixelsPerBeat; }
		void ScrollTo(f64 beat);
		void ScrollByHand(f32 distance);

		void UpdateTime(f32 top, f32 bottom);

		void DrawGrid(Painter& painter, const ui::Rect& area, f64 step);
		void DrawRuler(Painter& painter, const ui::Rect& area);
		void DrawFlag(Painter& painter, const ui::Rect& area, f64 beat, Paint paint, f32 size);
		void DrawPlayhead(Painter& painter, const ui::Rect& area) { DrawFlag(painter, area, mEngine.GetBeat(), theme::kPlayhead, 5.0f); }
		void DrawPlate(Painter& painter, Vec2 at, std::string_view text);
		static void DrawBar(Painter& painter, const ScrollBar& bar, bool down, f32 across, f32 thickness, Paint paint);

		bool OnWheel(Vec2 notches, Vec2 at) override;
		void OnPan(Vec2 distance) override;
	private:
		Settings mSettings;
		f64 mSeconds = 0.0;
	};
}
