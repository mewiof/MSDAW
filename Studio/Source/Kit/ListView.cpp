#include "Kit/ListView.h"

#include <algorithm>
#include <cmath>

namespace daw {
	ScrollBar ListView::MakeBar() const {
		return {2.0, GetHeight() - 4.0, (f64)GetRowCount() * mRowHeight, GetHeight(), mScroll};
	}

	std::optional<usize> ListView::GetRowAt(Vec2 at) const {
		if (at.x < 0.0f || at.y < 0.0f || at.x >= GetWidth() || at.y >= GetHeight())
			return std::nullopt;
		const usize row = (usize)((at.y + mScroll) / mRowHeight);
		return row < GetRowCount() ? std::optional(row) : std::nullopt;
	}

	void ListView::Reveal(usize row) {
		const f32 top = (f32)row * mRowHeight;
		mScroll = std::clamp(mScroll, std::min(top + mRowHeight - GetHeight(), top), top);
	}

	void ListView::Draw(Painter& painter) {
		const usize count = GetRowCount();
		const f32 height = painter.GetHeight();
		mScroll = std::clamp(mScroll, 0.0f, std::max((f32)count * mRowHeight - height, 0.0f));
		if (count == 0) {
			painter.Text({10.0f, 4.0f, painter.GetWidth() - 20.0f, mRowHeight}, GetHint(), {.size = theme::kFontCaption, .paint = theme::kTextDim});
			return;
		}
		const ScrollBar bar = MakeBar();
		const f32 width = painter.GetWidth() - (bar.IsNeeded() ? theme::kScrollBar : 0.0f);
		const Vec2 mouse = GetMouse();
		const std::optional<usize> under = IsHovered() && !mScrolling && !IsOnBar(mouse) ? GetRowAt(mouse) : std::nullopt;
		for (usize row = (usize)(mScroll / mRowHeight); row < count; ++row) {
			const f32 y = (f32)row * mRowHeight - mScroll;
			if (y >= height)
				break;
			DrawRow(painter, row, {0.0f, y, width, mRowHeight}, under == row);
			if (mPressed == row)
				DrawPress(painter, {0.0f, y, width, mRowHeight});
		}
		if (bar.IsNeeded()) {
			constexpr f32 kInset = 2.0f;
			const Paint paint = GetThumbPaint(IsHovered() && IsOnBar(mouse), mScrolling);
			painter.Fill({width + kInset, (f32)bar.GetThumb(), theme::kScrollBar - kInset * 2.0f, (f32)bar.GetThumbLength()}, paint, theme::kScrollBar / 2.0f - kInset);
		}
	}

	void ListView::OnPress(Vec2 at) {
		mFrom = at;
		mPressed.reset();
		mScrolling = IsOnBar(at);
		if (mScrolling) {
			const ScrollBar bar = MakeBar();
			mThumb = bar.GetThumb() - at.y;
			if (mThumb > 0.0 || mThumb < -bar.GetThumbLength())
				mThumb = -bar.GetThumbLength() * 0.5;
			mScroll = (f32)bar.ToPosition(at.y + mThumb);
			return;
		}
		mPressed = GetRowAt(at);
		if (mPressed)
			OnRowPress(*mPressed, at);
	}

	void ListView::OnDrag(Vec2 at) {
		constexpr f32 kThreshold = 5.0f;
		if (mScrolling) {
			mScroll = (f32)MakeBar().ToPosition(at.y + mThumb);
		} else if (mPressed && std::hypot(at.x - mFrom.x, at.y - mFrom.y) > kThreshold) {
			const usize row = *std::exchange(mPressed, std::nullopt);
			if (row < GetRowCount())
				OnRowDrag(row);
		}
	}

	void ListView::OnRelease() {
		mScrolling = false;
		const std::optional<usize> row = std::exchange(mPressed, std::nullopt);
		if (row && GetRowAt(GetMouse()) == row)
			OnRowClick(*row, mFrom);
	}

	void ListView::OnDoubleClick(Vec2 at) {
		const std::optional<usize> row = IsOnBar(at) ? std::nullopt : GetRowAt(at);
		if (row)
			OnRowDoubleClick(*row);
	}

	void ListView::OnRightClick(Vec2 at) {
		OnMenu(GetRowAt(at));
	}

	bool ListView::OnWheel(Vec2 notches, Vec2) {
		if (!MakeBar().IsNeeded())
			return false;
		mScroll -= notches.y * mRowHeight * 3.0f;
		return true;
	}
}
