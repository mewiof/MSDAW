#pragma once

#include "Kit/Painter.h"

#include <array>

namespace daw {
	class LevelMeter {
	public:
		void Update(const std::array<f32, 2>& peaks, f64 seconds);
		void Draw(Painter& painter, const ui::Rect& area) const;
	private:
		std::array<f32, 2> mLevels{};
		std::array<f64, 2> mClipped{-100.0, -100.0};
		f64 mSeconds = 0.0;
	};
}
