#pragma once

#include "Kit/Canvas.h"
#include "Screen/TimeView.h"

#include <optional>

namespace daw {
	class ListView : public Canvas {
	public:
		explicit ListView(Kit& kit, ElementHandle parent, std::string_view classes = "fill", f32 rowHeight = theme::kRowHeight) : Canvas(kit, parent, classes), mRowHeight(rowHeight) {}

		void Reveal(usize row);
		void ScrollToTop() { mScroll = 0.0f; }
	protected:
		virtual usize GetRowCount() const = 0;
		virtual void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) = 0;
		virtual std::string GetHint() const { return {}; }

		virtual void OnRowPress(usize, Vec2) {}
		virtual void OnRowClick(usize, Vec2) {}
		virtual void OnRowDoubleClick(usize) {}
		virtual void OnRowDrag(usize) {}
		virtual void OnMenu(std::optional<usize>) {}

		std::optional<usize> GetRowAt(Vec2 at) const;
		f32 GetRowHeight() const { return mRowHeight; }
		f32 GetScroll() const { return mScroll; }
		f32 GetRowWidth() const { return GetWidth() - (MakeBar().IsNeeded() ? theme::kScrollBar : 0.0f); }

		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnDrag(Vec2 at) override;
		void OnRelease() override;
		void OnDoubleClick(Vec2 at) override;
		void OnRightClick(Vec2 at) override;
		bool OnWheel(Vec2 notches, Vec2 at) override;
	private:
		ScrollBar MakeBar() const;
		bool IsOnBar(Vec2 at) const { return MakeBar().IsNeeded() && at.x >= GetWidth() - theme::kScrollBar; }

		f32 mRowHeight;
		f32 mScroll = 0.0f;
		std::optional<usize> mPressed;
		Vec2 mFrom;
		bool mScrolling = false;
		f64 mThumb = 0.0;
	};
}
