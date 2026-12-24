#include "Kit/Drag.h"

#include "Kit/Kit.h"

#include <utility>

namespace daw {
	void Drag::Start(std::string_view text) {
		mText = text;
		mActive = true;
		mReleased = false;
	}

	void Drag::Update() {
		constexpr f32 kRight = 14.0f;
		constexpr f32 kBelow = 10.0f;
		if (!mActive)
			return;
		ui::Context& context = mKit.GetContext();
		const Vec2 at = context.GetPointerPosition();
		// drop 1 frame later (context gets the last move after this)
		if (std::exchange(mReleased, !Input::IsMouseButtonDown(MouseButton::Left))) {
			mActive = false;
			mKit.Remove(mLabel);
			context.DeliverDrop({}, at);
			return;
		}
		context.UpdateDragTarget({}, at);
		if (!mLabel.IsValid()) {
			mLabel = mKit.Popup("hint");
			context.SetHoverable(mLabel, false);
			context.SetTextString(mLabel, mText);
			context.AppendChild(context.GetRoot(), mLabel);
		}
		mKit.Restyle(mLabel, [&](ui::Style& style) {
			style.left = ui::Length::Pixel(at.x / mKit.GetScale() + kRight);
			style.top = ui::Length::Pixel(at.y / mKit.GetScale() + kBelow);
		});
	}
}
