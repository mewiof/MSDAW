#pragma once

#include "Kit/Kit.h"

namespace daw {
	class Entry {
	public:
		explicit Entry(Kit& kit) : mKit(kit) {}

		void Open(ElementHandle parent, const ui::Rect& box, std::string_view text, std::function<void(std::string_view)> onCommit);
		void Close();
		bool IsOpen() const { return mField.IsValid(); }
		void Update();
	private:
		Kit& mKit;
		ElementHandle mField;
		bool mDone = false;
	};
}
