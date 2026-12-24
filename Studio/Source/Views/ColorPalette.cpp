#include "Views/ColorPalette.h"

#include "Edit/TrackEdits.h"

#include <cmath>
#include <optional>

namespace daw {
	namespace {
		constexpr u32 kColumns = 12;
		constexpr u32 kRows = 3;
		constexpr f32 kCell = 20.0f;

		Color ToColor(Paint paint) {
			const auto channel = [](f32 value) { return (u8)std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f); };
			return Color::RGB(channel(paint.r), channel(paint.g), channel(paint.b));
		}

		Color GetSwatch(u32 column, u32 row) {
			const Paint base = ToPaint(edits::GetTrackColor(column));
			return row == 1 ? edits::GetTrackColor(column) : ToColor(Mix(base, row == 0 ? theme::kText : theme::kTextDark, 0.4f));
		}

		std::optional<Color> FindSwatch(Vec2 at) {
			if (at.x < 0.0f || at.y < 0.0f || at.x >= kCell * (f32)kColumns || at.y >= kCell * (f32)kRows)
				return std::nullopt;
			return GetSwatch((u32)(at.x / kCell), (u32)(at.y / kCell));
		}
	}

	void ColorPalette::Open(Vec2 anchor, Color current, bool optional, Setter onPick) {
		Close();
		mCurrent = current;
		mOnPick = std::move(onPick);
		ui::Context& context = GetContext();
		mRoot = mKit.Popup("palette");
		mSwatches = std::make_unique<Swatches>(*this, mRoot);
		const ElementHandle bar = mKit.Box(mRoot, "row palette-bar");
		mMix = mKit.Button(bar, "Mix...", [this] { Mix(); }, "button");
		if (optional) {
			mKit.Box(bar, "fill");
			mKit.Button(bar, "None", [this] {
				mStudio.Later(mLife, [this] {
					const Setter pick = mOnPick;
					Close();
					pick({}, nullptr);
				});
			}, "button");
		}
		context.Events(mRoot).onPopupClosed = [this] { Close(); };
		context.OpenPopup(mRoot, anchor);
	}

	void ColorPalette::Close() {
		if (!mRoot.IsValid())
			return;
		ElementHandle root = std::exchange(mRoot, {});
		mSwatches.reset();
		if (!mKit.IsLive())
			return;
		if (GetContext().IsPopupOpen(root))
			GetContext().ClosePopup(root);
		mKit.Remove(root);
	}

	void ColorPalette::Mix() {
		const auto change = [this](Paint paint) {
			mCurrent = ToColor(paint);
			mOnPick(mCurrent, this);
		};
		ui::Widgets::OpenColorPicker(GetContext(), mMix, ToPaint(mCurrent), UISystem::GetDefaultFont(), theme::kFontCaption, mLife.Guard(change), {}, mLife.Guard([this] {
			if (mDocument.GetDragOwner() == this)
				mDocument.EndDrag();
		}));
	}

	void ColorPalette::Swatches::Draw(Painter& painter) {
		const Vec2 mouse = GetMouse();
		for (u32 row = 0; row < kRows; ++row) {
			for (u32 column = 0; column < kColumns; ++column) {
				const ui::Rect cell((f32)column * kCell, (f32)row * kCell, kCell, kCell);
				const Color color = GetSwatch(column, row);
				painter.Fill({cell.x + 1.0f, cell.y + 1.0f, kCell - 2.0f, kCell - 2.0f}, ToPaint(color), theme::kRadius);
				const bool over = IsHovered() && mouse.x >= cell.x && mouse.y >= cell.y && mouse.x < cell.x + kCell && mouse.y < cell.y + kCell;
				if (over || color == mPalette.mCurrent)
					painter.Frame(cell, over ? theme::kText : theme::kAccent, 2.0f, theme::kRadius);
			}
		}
	}

	void ColorPalette::Swatches::OnRelease() {
		const std::optional<Color> color = FindSwatch(GetMouse());
		if (!color)
			return;
		mPalette.mStudio.Later(mPalette.mLife, [&palette = mPalette, color = *color] {
			const Setter pick = palette.mOnPick;
			palette.Close();
			pick(color, nullptr);
		});
	}
}
