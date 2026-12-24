#pragma once

#include "Kit/Kit.h"

namespace daw {
	class Splitter {
	public:
		Splitter(Kit& kit, ElementHandle parent, bool horizontal, std::function<void()> onStart, std::function<void(f32)> onMove);

		ElementHandle GetElement() const { return mElement; }
	private:
		ElementHandle mElement;
	};
}
