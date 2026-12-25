#pragma once

#include "Kit/Kit.h"
#include "Kit/Painter.h"

namespace daw {
	class Canvas {
	public:
		Canvas(Kit& kit, ElementHandle parent, std::string_view classes);
		virtual ~Canvas();
		Canvas(const Canvas&) = delete;
		Canvas& operator=(const Canvas&) = delete;

		ElementHandle GetElement() const { return mElement; }
		f32 GetWidth() const;
		f32 GetHeight() const;
		Vec2 GetMouse() const;
		bool IsHovered() const;
		bool IsPressed() const;
	protected:
		virtual void Draw(Painter& painter) = 0;

		virtual void OnPress(Vec2) {}
		virtual void OnDrag(Vec2) {}
		virtual void OnRelease() {}
		virtual void OnDoubleClick(Vec2) {}

		virtual void OnRightClick(Vec2) {}
		virtual void OnPan(Vec2) {}
		virtual bool OnWheel(Vec2, Vec2) { return false; }

		void TakeDrops();
		virtual bool OnDragOver(Vec2) { return false; }
		virtual void OnDrop(Vec2) {}
		bool IsDropTarget() const;

		KeyMod GetMods() const { return mCanvasKit.GetContext().GetPointerMods(); }
		void SetCursor(SystemCursor cursor);
		void SetHint(std::string_view text) { mCanvasKit.GetHint().Show(text); }
		void KeepMouse();

		// for presses that change nothing else on screen
		void DrawPress(Painter& painter, const ui::Rect& area, Paint paint = theme::kGhostPressed) const;
		void DrawBorder(Painter& painter) const;
		static Paint GetThumbPaint(bool lit, bool held) { return held ? theme::kTextMuted : lit ? theme::kPressed : theme::kHover; }
	private:
		Vec2 ToCanvas(Vec2 screen) const;

		Kit& mCanvasKit;
		ElementHandle mElement;
		SystemCursor mCursor = SystemCursor::Arrow;
		u32 mClaim = 0;
		Vec2 mPressed;
		bool mMoved = false;
	};
}
