#include "Kit/Canvas.h"

#include <cmath>

namespace daw {
	static constexpr f32 kClickReach = 4.0f;

	Canvas::Canvas(Kit& kit, ElementHandle parent, std::string_view classes) : mCanvasKit(kit) {
		mElement = kit.Box(parent, classes);
		ui::ElementEvents& events = kit.GetContext().Events(mElement);
		events.onMouseDown = [this] {
			mPressed = mCanvasKit.GetContext().GetPointerPosition();
			mMoved = false;
			OnPress(GetMouse());
		};
		events.onPressDrag = [this](Vec2 screen) {
			mMoved |= std::hypot(screen.x - mPressed.x, screen.y - mPressed.y) > kClickReach * mCanvasKit.GetScale();
			OnDrag(ToCanvas(screen));
		};
		events.onPressEnd = [this] {
			if (mClaim)
				mCanvasKit.GetContext().ReleasePointer(std::exchange(mClaim, 0));
			OnRelease();
		};
		events.onDoubleClick = [this] {
			// not if the 2nd press became a drag
			if (!mMoved)
				OnDoubleClick(GetMouse());
		};
		kit.SetRightPress(mElement, [this] { OnRightClick(GetMouse()); });
		events.onMiddleDrag = [this](Vec2 pixels) { OnPan(pixels / mCanvasKit.GetScale()); };
		events.onWheel = [this](Vec2 notches) { return OnWheel(notches, GetMouse()); };
		events.customDraw = [this](ui::Context& context, ElementHandle self, ui::PaintScope& scope) {
			Painter painter(scope, mCanvasKit.GetTexts(), mCanvasKit.GetIcons(), context.GetLayout(self).borderBox, context.GetContentScale());
			Draw(painter);
		};
	}

	void Canvas::TakeDrops() {
		ui::ElementEvents& events = mCanvasKit.GetContext().Events(mElement);
		events.onDragOver = [this](const ui::DragPayload&) { return OnDragOver(GetMouse()); };
		events.onDrop = [this](const ui::DragPayload&, Vec2 screen) { OnDrop(ToCanvas(screen)); };
	}

	Canvas::~Canvas() {
		mCanvasKit.SetRightPress(mElement, {});
		if (!mCanvasKit.IsLive() || !mCanvasKit.GetContext().IsAlive(mElement))
			return;
		if (mClaim)
			mCanvasKit.GetContext().ReleasePointer(mClaim);
		// element outlives this by 1 frame
		mCanvasKit.GetContext().Events(mElement) = {};
		mCanvasKit.Remove(mElement);
	}

	f32 Canvas::GetWidth() const {
		return mCanvasKit.GetContext().GetLayout(mElement).borderBox.w / mCanvasKit.GetScale();
	}

	f32 Canvas::GetHeight() const {
		return mCanvasKit.GetContext().GetLayout(mElement).borderBox.h / mCanvasKit.GetScale();
	}

	Vec2 Canvas::ToCanvas(Vec2 screen) const {
		const ui::Rect& box = mCanvasKit.GetContext().GetLayout(mElement).borderBox;
		return Vec2(screen.x - box.x, screen.y - box.y) / mCanvasKit.GetScale();
	}

	Vec2 Canvas::GetMouse() const {
		return ToCanvas(mCanvasKit.GetContext().GetPointerPosition(mElement));
	}

	bool Canvas::IsHovered() const {
		const ui::Element* element = mCanvasKit.GetContext().GetElement(mElement);
		return element && HasAnyFlag(element->flags, ui::ElementFlags::Hovered | ui::ElementFlags::Pressed);
	}

	bool Canvas::IsPressed() const {
		const ui::Element* element = mCanvasKit.GetContext().GetElement(mElement);
		return element && HasFlag(element->flags, ui::ElementFlags::Pressed);
	}

	bool Canvas::IsDropTarget() const {
		const ui::Element* element = mCanvasKit.GetContext().GetElement(mElement);
		return element && HasFlag(element->flags, ui::ElementFlags::DropHover);
	}

	void Canvas::SetCursor(SystemCursor cursor) {
		if (cursor == mCursor)
			return;
		mCursor = cursor;
		mCanvasKit.Restyle(mElement, [&](ui::Style& style) { style.cursor = cursor; });
	}

	void Canvas::KeepMouse() {
		if (!mClaim)
			mClaim = mCanvasKit.GetContext().ClaimPointer(mElement, CursorMode::Wrapped);
	}

	void Canvas::DrawPress(Painter& painter, const ui::Rect& area, Paint paint) const {
		if (IsPressed())
			painter.Fill(area, paint);
	}

	void Canvas::DrawBorder(Painter& painter) const {
		painter.Frame(painter.GetArea(), IsPressed() ? theme::kBorderStrong : theme::kBorder, 1.0f, theme::kRadius);
	}
}
