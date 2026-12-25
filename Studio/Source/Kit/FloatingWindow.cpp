#include "Kit/FloatingWindow.h"

#include <algorithm>

namespace daw {
	FloatingWindow::FloatingWindow(Kit& kit, ElementHandle root, std::string_view title, Vec2 size) : mKit(kit), mRoot(root), mSize(size) {
		mElement = kit.Box(root, "floating");
		const ElementHandle bar = kit.Box(mElement, "floating-title");
		kit.Label(bar, title, "label name fill");
		mClose = IconButton(kit, bar, Icon::Close, "Close", [this] { SetOpen(false); });
		mBody = kit.Box(mElement, "floating-body");
		ui::ElementEvents& events = kit.GetContext().Events(bar);
		events.onMouseDown = [this] { mGrab = mKit.GetContext().GetPointerPosition() / mKit.GetScale() - mAt; };
		events.onPressDrag = [this](Vec2 at) { mAt = at / mKit.GetScale() - mGrab; };
		kit.SetShown(mElement, false);
	}

	void FloatingWindow::SetOpen(bool open) {
		mOpen = open;
		mKit.SetShown(mElement, open);
		if (open)
			mKit.GetContext().AppendChild(mRoot, mElement);
	}

	bool FloatingWindow::IsUnderMouse() const {
		const ui::Context& context = mKit.GetContext();
		for (ElementHandle at = context.GetHovered(); context.IsAlive(at);) {
			if (at == mElement)
				return true;
			const u32 parent = context.GetElement(at)->parent;
			at = parent == ui::INVALID_UI_INDEX ? ElementHandle() : context.MakeHandle(parent);
		}
		return false;
	}

	void FloatingWindow::Update() {
		const ui::Rect area = mKit.GetBox(mRoot);
		if (!mOpen || area.w <= 0.0f)
			return;
		if (Input::WasMouseButtonPressed(MouseButton::Left) && IsUnderMouse())
			mKit.GetContext().AppendChild(mRoot, mElement);
		const Vec2 size(std::min(mSize.x, area.w), std::min(mSize.y, area.h));
		if (!mPlaced)
			mAt = Vec2(area.w - size.x, area.h - size.y) / 2.0f;
		mPlaced = true;
		mAt = Vec2(std::clamp(mAt.x, 0.0f, area.w - size.x), std::clamp(mAt.y, 0.0f, area.h - size.y));
		mKit.Place(mElement, mAt.x, mAt.y, size.x, size.y);
	}
}
