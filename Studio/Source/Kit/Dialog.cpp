#include "Kit/Dialog.h"

namespace daw {
	ElementHandle Dialog::Open(std::string_view title, f32 width, std::function<void()> onCancel) {
		Close();
		ui::Context& context = mKit.GetContext();
		mOnCancel = std::move(onCancel);
		mRoot = mKit.Popup("dialog");
		mKit.SetWidth(mRoot, width);
		mKit.Label(mRoot, title, "dialog-title");
		mBody = mKit.Box(mRoot, "dialog-body");
		const ElementHandle bar = mKit.Box(mRoot, "dialog-bar");
		mSide = mKit.Box(bar, "row fill");
		mButtons = mKit.Box(bar, "row");
		context.Events(mRoot).onPopupClosed = [this] {
			mKit.Remove(mRoot);
			if (const std::function<void()> cancel = std::exchange(mOnCancel, {}))
				cancel();
		};
		context.OpenPopup(mRoot, {}, ui::PopupFlags::Center | ui::PopupFlags::Scrim | ui::PopupFlags::NoOutsideDismiss);
		return mBody;
	}

	void Dialog::AddText(std::string_view text) {
		mKit.Label(mBody, text, "dialog-text");
	}

	ElementHandle Dialog::AddButton(std::string_view text, std::function<void()> onClick, bool chosen) {
		const ElementHandle button = mKit.Button(
			mButtons, text, [this, onClick = std::move(onClick)] {
				const std::function<void()> answer = onClick;
				Close();
				if (answer)
					answer();
			},
			chosen ? "button dialog-button button-on" : "button dialog-button");
		if (chosen)
			mKit.GetContext().SetPopupDefaultButton(mRoot, button);
		return button;
	}

	ElementHandle Dialog::AddSideButton(std::string_view text, std::function<void()> onClick) {
		return mKit.Button(mSide, text, std::move(onClick), "button dialog-button dialog-side");
	}

	void Dialog::Close() {
		mOnCancel = {};
		if (!mRoot.IsValid() || !mKit.IsLive())
			return;
		mKit.GetContext().ClosePopup(mRoot);
		mKit.Remove(mRoot);
	}
}
