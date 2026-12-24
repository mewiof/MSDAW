#pragma once

#include "Kit/Painter.h"
#include "Screen/LogAxis.h"

namespace daw {
	inline void DrawFrequencyGrid(Painter& painter, const LogAxis& axis, f32 top, f32 bottom) {
		for (const AxisTick& tick : screen::GetTicks(axis)) {
			const f32 x = (f32)axis.ToPosition(tick.value);
			painter.Vertical(x, top, bottom, tick.main ? theme::kGridBar : theme::kGridSub);
			if (tick.main && tick.value > axis.low * 1.5)
				painter.Text({x + 3.0f, bottom - 14.0f, 30.0f, 13.0f}, screen::FormatTick(tick.value), {.size = theme::kFontCaption, .paint = theme::kTextDim});
		}
	}
}
