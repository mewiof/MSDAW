#pragma once

#include "Kit/Canvas.h"

namespace daw {
	class ProgressBar final : public Canvas {
	public:
		ProgressBar(Kit& kit, ElementHandle parent, std::string_view classes = "progress") : Canvas(kit, parent, classes) {}

		void SetPosition(f32 position) { mPosition = position; }
	protected:
		void Draw(Painter& painter) override {
			painter.Fill(painter.GetArea(), theme::kWell, theme::kRadius);
			painter.Fill({0.0f, 0.0f, painter.GetWidth() * mPosition, painter.GetHeight()}, theme::kAccent, theme::kRadius);
		}
	private:
		f32 mPosition = 0.0f;
	};
}
