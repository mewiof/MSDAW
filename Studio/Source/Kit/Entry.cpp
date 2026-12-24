#include "Kit/Entry.h"

namespace daw {
	void Entry::Open(ElementHandle parent, const ui::Rect& box, std::string_view text, std::function<void(std::string_view)> onCommit) {
		Close();
		mDone = false;
		mField = mKit.Field(
			parent, text, [this, onCommit = std::move(onCommit)](std::string_view typed) {
				mDone = true;
				onCommit(typed);
			},
			"entry");
		mKit.Place(mField, box.x, box.y, box.w, box.h);
		mKit.GetContext().SetFocus(mField);
	}

	void Entry::Close() {
		if (!mField.IsValid())
			return;
		if (mKit.IsLive() && mKit.GetContext().GetFocused() == mField)
			mKit.GetContext().ClearFocus();
		mKit.Remove(mField);
	}

	void Entry::Update() {
		if (mField.IsValid() && (mDone || mKit.GetContext().GetFocused() != mField))
			Close();
	}
}
