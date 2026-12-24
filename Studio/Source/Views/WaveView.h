#pragma once

#include "App/View.h"
#include "Kit/Canvas.h"
#include "Screen/TimeView.h"

namespace daw {
	class WaveView final : public Canvas, View {
	public:
		WaveView(Studio& studio, ElementHandle parent) : Canvas(studio.GetKit(), parent, "graph"), View(studio) {}

		void Update(ClipID clip);
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnDrag(Vec2 at) override;
		void OnRelease() override;
		void OnDoubleClick(Vec2 at) override;
		bool OnWheel(Vec2 notches, Vec2 at) override;
		void OnPan(Vec2 distance) override;
	private:
		enum class Part : u8 {
			None,
			Start,
			End,
			Window,
			Bar
		};
		Part Find(Vec2 at) const;
		const Clip* GetClip() const;
		f32 ToX(f64 seconds) const { return (f32)mTime.ToX(seconds); }
		ScrollBar MakeBar() const;
		void ScrollTo(f64 seconds);
		void ShowAll();

		ClipID mClip;
		TimeView mTime = {0.0, 50.0};
		f64 mLength = 0.0;
		Part mHand = Part::None;
		Vec2 mFrom;
		f64 mThumb = 0.0;
	};
}
