#pragma once

#include "Kit/Canvas.h"

#include <functional>
#include <string>

namespace daw {
	class CheckBox final : public Canvas {
	public:
		CheckBox(Kit& kit, ElementHandle parent, std::string text, std::function<bool()> get, std::function<void(bool)> set, std::string_view classes = "check");

		void SetEnabled(bool enabled) { mEnabled = enabled; }
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
	private:
		std::string mText;
		std::function<bool()> mGet;
		std::function<void(bool)> mSet;
		bool mEnabled = true;
	};
}
