#pragma once

#include "Kit/Drag.h"
#include "Kit/Hint.h"
#include "Kit/Icons.h"
#include "Kit/TextCache.h"

#include <functional>
#include <string_view>
#include <unordered_map>

namespace daw {
	using ui::ElementHandle;

	class Kit {
	public:
		explicit Kit(ui::Context& context);
		Kit(const Kit&) = delete;
		Kit& operator=(const Kit&) = delete;

		ui::Context& GetContext() { return mContext; }
		bool IsLive() const { return UISystem::IsContextLive(&mContext); }
		TextCache& GetTexts() { return mTexts; }
		Icons& GetIcons() { return mIcons; }
		Hint& GetHint() { return mHint; }
		Drag& GetDrag() { return mDrag; }
		f32 GetScale() const { return mContext.GetContentScale(); }
		void Update();
		// boxes are up to date after this (not from a UI callback)
		void Settle() { mContext.Update(); }

		ElementHandle Box(ElementHandle parent, std::string_view classes = {});
		ElementHandle Popup(std::string_view classes);
		ElementHandle Label(ElementHandle parent, std::string_view text, std::string_view classes = "label");
		ElementHandle Button(ElementHandle parent, std::string_view text, std::function<void()> onClick, std::string_view classes = "button");
		ElementHandle Picture(ElementHandle parent, Icon icon, f32 size, Paint paint);
		ElementHandle Field(ElementHandle parent, std::string_view text, std::function<void(std::string_view)> onCommit, std::string_view classes = {});
		ElementHandle Scroller(ElementHandle parent, std::string_view classes = "fill");

		// empty = none
		void SetRightPress(ElementHandle element, std::function<void()> onPress);
		void Remove(ElementHandle& element);
		void Clear(ElementHandle element) { mContext.ClearChildren(element); }

		void AddClasses(ElementHandle element, std::string_view classes);
		void SetClass(ElementHandle element, std::string_view name, bool on);
		void SetText(ElementHandle element, std::string_view text);
		void SetShown(ElementHandle element, bool shown);
		bool IsShown(ElementHandle element) const;
		template <typename Change>
		void Restyle(ElementHandle element, Change&& change) {
			ui::Style style = mContext.GetStyle(element);
			change(style);
			if (!(style == mContext.GetStyle(element)))
				mContext.SetStyle(element, style);
		}
		void SetWidth(ElementHandle element, f32 width);
		void SetHeight(ElementHandle element, f32 height);
		void Place(ElementHandle element, f32 x, f32 y, f32 width, f32 height);

		ui::Rect GetBox(ElementHandle element) const;
		Vec2 GetUnder(ElementHandle element) const;
	private:
		void PressRight();

		ui::Context& mContext;
		TextCache mTexts;
		Icons mIcons;
		Hint mHint;
		Drag mDrag{*this};
		std::unordered_map<u64, std::function<void()>> mRightPresses;
		bool mLosesRelease = false;
	};

	class IconButton {
	public:
		struct Look {
			f32 size = 14.0f;
			std::string_view classes = "icon-button";
			Paint paint = theme::kTextMuted;
			Paint lit = theme::kAccent;
		};

		IconButton() = default;
		IconButton(Kit& kit, ElementHandle parent, Icon icon, std::string_view tooltip, std::function<void()> onClick) : IconButton(kit, parent, icon, tooltip, std::move(onClick), Look()) {}
		IconButton(Kit& kit, ElementHandle parent, Icon icon, std::string_view tooltip, std::function<void()> onClick, const Look& look);

		ElementHandle GetElement() const { return mButton; }
		void SetIcon(Icon icon);
		void SetOn(bool on);
		void SetEnabled(bool enabled);
		void SetTooltip(std::string_view text);
	private:
		void Show();

		Kit* mKit = nullptr;
		ElementHandle mButton;
		ElementHandle mPicture;
		Look mLook;
		Icon mIcon = Icon::None;
		bool mOn = false;
		bool mEnabled = true;
		std::string mTooltip;
	};
}
