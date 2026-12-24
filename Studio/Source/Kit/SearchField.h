#pragma once

#include "Kit/Kit.h"

namespace daw {
	class SearchField {
	public:
		SearchField(Kit& kit, ElementHandle parent, std::string_view hint, std::function<void(std::string_view)> onChange, std::function<bool(Key)> onKey = {});
		~SearchField();
		SearchField(const SearchField&) = delete;
		SearchField& operator=(const SearchField&) = delete;

		void Focus();
		void Clear();
	private:
		void Show();

		Kit& mKit;
		std::function<void(std::string_view)> mOnChange;
		ElementHandle mField;
		ElementHandle mHint;
		IconButton mClear;
	};
}
