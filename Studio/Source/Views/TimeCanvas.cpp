#include "Views/TimeCanvas.h"

#include <algorithm>
#include <cmath>

namespace daw {
	void TimeCanvas::Zoom(f32 x, f64 factor) {
		TimeView time = GetTime();
		time.Zoom(x - mSettings.left, factor, mSettings.farthest, mSettings.nearest);
		SetTime(time);
	}

	void TimeCanvas::ScrollTo(f64 beat) {
		TimeView time = GetTime();
		time.beat = std::clamp(beat, 0.0, std::max(GetEnd() - GetShown(), 0.0));
		SetTime(time);
	}

	void TimeCanvas::ScrollByHand(f32 distance) {
		if (mEngine.IsPlaying())
			mPreferences.follow = false;
		ScrollTo(GetTime().beat + distance / GetTime().pixelsPerBeat);
	}

	void TimeCanvas::UpdateTime(f32 top, f32 bottom) {
		const f64 passed = std::clamp(mStudio.GetSeconds() - mSeconds, 0.0, 0.1);
		mSeconds = mStudio.GetSeconds();
		if (IsCarrying()) {
			const Vec2 at = GetMouse();
			const f32 across = (f32)(screen::GetEdgeSpeed(at.x - mSettings.left, GetTimeWidth()) * passed);
			const f32 down = (f32)(screen::GetEdgeSpeed(at.y - top, bottom - top) * passed);
			if (across != 0.0f)
				ScrollTo(GetTime().beat + across / GetTime().pixelsPerBeat);
			if (down != 0.0f)
				ScrollDown(down);
			if (across != 0.0f || down != 0.0f)
				MoveHand(at);
		} else if (mEngine.IsPlaying() && mPreferences.follow && !IsPressed()) {
			ScrollTo(GetTime().Follow(mEngine.GetBeat(), GetTimeWidth(), mPreferences.followMode == Preferences::Follow::Continuous));
		}
	}

	bool TimeCanvas::OnWheel(Vec2 notches, Vec2 at) {
		constexpr f32 kNotch = 80.0f;
		if (HasFlag(GetMods(), KeyMod::Ctrl))
			Zoom(at.x, std::pow(1.1, (f64)notches.y));
		else if (HasFlag(GetMods(), KeyMod::Shift))
			ScrollByHand(-(notches.y + notches.x) * kNotch);
		else if (notches.x != 0.0f)
			ScrollByHand(notches.x * kNotch);
		else
			ScrollDown(-notches.y * kNotch);
		return true;
	}

	void TimeCanvas::OnPan(Vec2 distance) {
		if (distance.x != 0.0f)
			ScrollByHand(-distance.x);
		if (distance.y != 0.0f)
			ScrollDown(-distance.y);
	}

	void TimeCanvas::DrawGrid(Painter& painter, const ui::Rect& area, f64 step) {
		for (const GridTick& tick : screen::GetTicks(GetTime(), GetTimeWidth(), step, mDocument.Get().signature)) {
			const Paint paint = tick.mark == grid::Mark::Bar ? theme::kGridBar : tick.mark == grid::Mark::Beat ? theme::kGridBeat : theme::kGridSub;
			painter.Vertical(ToX(tick.beat), area.y, area.y + area.h, paint);
		}
	}

	void TimeCanvas::DrawRuler(Painter& painter, const ui::Rect& area) {
		const TimeSignature& signature = mDocument.Get().signature;
		painter.Fill(area, theme::kHeader);
		painter.PushClip(area);
		const f64 step = screen::GetLabelStep(GetTime().pixelsPerBeat, signature);
		const f32 bottom = area.y + area.h;
		const f32 middle = area.y + area.h * 0.5f;
		for (const GridTick& tick : screen::GetTicks(GetTime(), GetTimeWidth(), screen::GetTickStep(GetTime().pixelsPerBeat, signature), signature)) {
			const f64 labels = tick.beat / step;
			const f32 x = ToX(tick.beat);
			if (std::abs(labels - std::round(labels)) > 1e-6) {
				painter.Vertical(x, bottom - area.h * 0.2f, bottom, theme::kGridBar);
				continue;
			}
			const bool bar = tick.mark == grid::Mark::Bar;
			painter.Vertical(x, middle, bottom, bar ? theme::kBorderStrong : theme::kGridBar);
			painter.Text({x + 4.0f, middle - 4.0f, 60.0f, 15.0f}, screen::FormatLabel(tick.beat, signature), {.size = theme::kFontCaption, .paint = bar ? theme::kText : theme::kTextMuted});
		}
		painter.PopClip();
		painter.Horizontal(bottom - painter.GetPixel(), area.x, area.x + area.w, theme::kBorder);
	}

	void TimeCanvas::DrawFlag(Painter& painter, const ui::Rect& area, f64 beat, Paint paint, f32 size) {
		const f32 x = ToX(beat);
		if (x < area.x - size || x > area.x + area.w + size)
			return;
		painter.PushClip(area);
		painter.Vertical(x, area.y, area.y + area.h, paint);
		const f32 pixel = painter.GetPixel();
		const f32 center = std::round(x / pixel) * pixel + pixel * 0.5f;
		for (f32 down = 0.0f; down < size * 1.2f; down += pixel) {
			const f32 half = size * (1.0f - down / (size * 1.2f));
			painter.Fill({center - half, area.y + down, half * 2.0f, pixel}, paint);
		}
		painter.PopClip();
	}

	void TimeCanvas::DrawPlate(Painter& painter, Vec2 at, std::string_view text) {
		const TextLook look = {.size = theme::kFontCaption, .paint = theme::kText};
		const f32 width = painter.Measure(text, look).x + 12.0f;
		constexpr f32 kHeight = 18.0f;
		f32 x = at.x + 14.0f;
		if (x + width > painter.GetWidth())
			x = at.x - 10.0f - width;
		const f32 y = std::clamp(at.y - kHeight - 8.0f, 2.0f, std::max(painter.GetHeight() - kHeight - 2.0f, 2.0f));
		painter.Fill({x, y, width, kHeight}, theme::kOverlay, theme::kRadius);
		painter.Frame({x, y, width, kHeight}, theme::kBorderStrong, 1.0f, theme::kRadius);
		painter.Text({x + 6.0f, y, width - 6.0f, kHeight}, text, look);
	}

	void TimeCanvas::DrawBar(Painter& painter, const ScrollBar& bar, bool down, f32 across, f32 thickness, bool lit) {
		const f32 inset = 2.0f;
		const f32 from = (f32)bar.GetThumb();
		const f32 length = (f32)bar.GetThumbLength();
		const ui::Rect thumb = down ? ui::Rect(across + inset, from, thickness - inset * 2.0f, length) : ui::Rect(from, across + inset, length, thickness - inset * 2.0f);
		painter.Fill(thumb, lit ? theme::kPressed : theme::kHover, (thickness - inset * 2.0f) / 2.0f);
	}
}
