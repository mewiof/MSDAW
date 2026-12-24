#include "Kit/SearchField.h"

namespace daw {
	SearchField::SearchField(Kit& kit, ElementHandle parent, std::string_view hint, std::function<void(std::string_view)> onChange, std::function<bool(Key)> onKey) : mKit(kit), mOnChange(std::move(onChange)) {
		const ElementHandle row = kit.Box(parent, "search");
		kit.Picture(row, Icon::Search, 12.0f, theme::kTextDim);
		mField = kit.Field(row, "", {}, "search-field");
		mHint = kit.Label(row, hint, "search-hint");
		IconButton::Look look;
		look.size = 10.0f;
		look.classes = "tool-button";
		mClear = IconButton(kit, row, Icon::Close, "Clear search", [this] { Clear(); }, look);
		ui::ElementEvents& events = kit.GetContext().Events(mField);
		events.onTextChange = [this](std::string_view text) {
			Show();
			mOnChange(text);
		};
		if (onKey)
			events.onKeyDown = [onKey = std::move(onKey)](Key key, KeyMod) { return onKey(key); };
		Show();
	}

	SearchField::~SearchField() {
		if (mKit.IsLive() && mKit.GetContext().IsAlive(mField))
			mKit.GetContext().Events(mField) = {};
	}

	void SearchField::Show() {
		const bool empty = mKit.GetContext().GetTextString(mField).empty();
		mKit.SetShown(mHint, empty);
		mKit.SetShown(mClear.GetElement(), !empty);
	}

	void SearchField::Focus() {
		mKit.GetContext().SetFocus(mField);
	}

	void SearchField::Clear() {
		mKit.SetText(mField, "");
		Show();
		mOnChange({});
	}
}
