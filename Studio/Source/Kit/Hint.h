#pragma once

#include "Kit/Theme.h"

#include <string>
#include <string_view>

namespace daw {
	class Hint {
	public:
		explicit Hint(ui::Context& context) : mContext(context) {}

		void Show(std::string_view text) { mWanted = text; }
		void Update();
	private:
		void Hide();

		ui::Context& mContext;
		ui::ElementHandle mElement;
		std::string mWanted;
		std::string mText;
		bool mPlaced = false;
		f64 mSince = 0.0;
		f64 mHidden = -1.0;
		Vec2 mMouse;
	};
}
