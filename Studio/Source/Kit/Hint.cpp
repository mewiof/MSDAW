#include "Kit/Hint.h"

#include <algorithm>
#include <utility>

namespace daw {
	namespace {
		constexpr f64 kDelaySeconds = 0.5;
		constexpr f64 kNextSeconds = 0.08;
		constexpr f64 kRecentSeconds = 0.4;
		constexpr f32 kDistance = 18.0f;
	}

	void Hint::Hide() {
		if (!mContext.IsAlive(mElement))
			return;
		mContext.DestroyElementNextUpdate(mElement);
		mElement = {};
		mHidden = Time::GetRealtimeSinceStartup();
	}

	void Hint::Update() {
		const f64 now = Time::GetRealtimeSinceStartup();
		const std::string wanted = std::exchange(mWanted, {});
		if (wanted != mText || Input::IsMouseButtonDown(MouseButton::Left)) {
			mText = wanted;
			mSince = now;
			Hide();
		}
		const ui::Element* root = mContext.GetElement(mContext.GetRoot());
		if (mText.empty() || !root)
			return;
		if (!mContext.IsAlive(mElement)) {
			if (now - mSince < (mSince - mHidden < kRecentSeconds ? kNextSeconds : kDelaySeconds))
				return;
			mElement = mContext.CreateElement();
			mContext.AddClass(mElement, StringHash("hint"));
			ui::Style style;
			style.font = UISystem::GetDefaultFont();
			style.opacity = 0.0f;
			mContext.SetStyle(mElement, style);
			mContext.SetHoverable(mElement, false);
			mContext.SetTextString(mElement, mText);
			mContext.AppendChild(mContext.GetRoot(), mElement);
			mMouse = mContext.GetPointerPosition();
			mPlaced = false;
			return;
		}
		if (std::exchange(mPlaced, true))
			return;
		const f32 scale = mContext.GetContentScale();
		const ui::Rect& window = mContext.GetLayout(mContext.GetRoot()).borderBox;
		const ui::Rect& box = mContext.GetLayout(mElement).borderBox;
		f32 y = mMouse.y + kDistance * scale;
		if (y + box.h > window.h)
			y = mMouse.y - kDistance * 0.5f * scale - box.h;
		ui::Style style = mContext.GetStyle(mElement);
		style.left = ui::Length::Pixel(std::clamp(mMouse.x, 0.0f, std::max(window.w - box.w, 0.0f)) / scale);
		style.top = ui::Length::Pixel(std::max(y, 0.0f) / scale);
		style.opacity = 1.0f;
		mContext.SetStyle(mElement, style);
	}
}
