#include "Kit/CheckBox.h"

namespace daw {
	CheckBox::CheckBox(Kit& kit, ElementHandle parent, std::string text, std::function<bool()> get, std::function<void(bool)> set, std::string_view classes) : Canvas(kit, parent, classes), mText(std::move(text)), mGet(std::move(get)), mSet(std::move(set)) {
		SetCursor(SystemCursor::Hand);
	}

	void CheckBox::Draw(Painter& painter) {
		constexpr f32 kBox = 14.0f;
		const f32 height = painter.GetHeight();
		const ui::Rect box(0.0f, std::round((height - kBox) / 2.0f), kBox, kBox);
		const bool on = mGet();
		const bool lit = mEnabled && IsHovered();
		if (on && mEnabled)
			painter.Fill(box, lit ? theme::kAccentHover : theme::kAccent, theme::kRadius);
		else
			painter.Fill(box, theme::kWell, theme::kRadius);
		if (!on || !mEnabled)
			painter.Frame(box, lit ? theme::kBorderStrong : theme::kHover, 1.0f, theme::kRadius);
		if (on)
			painter.Icon(Icon::Check, box.x + kBox / 2.0f, box.y + kBox / 2.0f, 11.0f, mEnabled ? theme::kTextDark : theme::kTextDim);
		painter.Text({kBox + 8.0f, 0.0f, painter.GetWidth() - kBox - 8.0f, height}, mText, {.size = theme::kFontBody, .paint = mEnabled ? theme::kText : theme::kTextDim});
	}

	void CheckBox::OnPress(Vec2) {
		if (mEnabled)
			mSet(!mGet());
	}
}
