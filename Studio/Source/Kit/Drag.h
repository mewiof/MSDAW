#pragma once

#include "Kit/Theme.h"

#include <string>
#include <string_view>

namespace daw {
	class Kit;

	class Drag {
	public:
		explicit Drag(Kit& kit) : mKit(kit) {}

		void Start(std::string_view text);
		void Update();
	private:
		Kit& mKit;
		ui::ElementHandle mLabel;
		std::string mText;
		bool mActive = false;
		bool mReleased = false;
	};
}
