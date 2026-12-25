#include "Kit/Kit.h"

namespace daw {
	// an index can be used again before its old owner is gone
	static u64 GetKey(ElementHandle element) {
		return (u64)element.generation << 32 | element.index;
	}

	Kit::Kit(ui::Context& context) : mContext(context), mTexts(context), mHint(context) {
		theme::Install(context);
	}

	void Kit::Update() {
		mTexts.Update();
		mHint.Update();
		mDrag.Update();
		for (const InputEvent& event : Input::GetFrameEvents()) {
			const bool left = event.button == MouseButton::Left;
			if (event.type == InputEventType::MouseDown && left) {
				mLosesRelease = false;
			} else if (event.type == InputEventType::MouseDown && event.button == MouseButton::Right && !Input::IsMouseButtonDown(MouseButton::Left)) {
				PressRight();
			} else if (event.type == InputEventType::MouseUp && !left) {
				mLosesRelease = true;
			} else if (event.type == InputEventType::MouseUp && std::exchange(mLosesRelease, false)) {
				// the engine drops it outside of the window if another button was released during the press
				mContext.InjectInput(event);
				Settle();
			}
		}
	}

	void Kit::PressRight() {
		// toolkit's onRightClick comes with the release (too late for a menu)
		const auto pressed = mRightPresses.find(GetKey(mContext.HitTest(mContext.GetPointerPosition())));
		if (pressed != mRightPresses.end())
			std::function<void()>(pressed->second)();
	}

	void Kit::SetRightPress(ElementHandle element, std::function<void()> onPress) {
		if (onPress)
			mRightPresses[GetKey(element)] = std::move(onPress);
		else
			mRightPresses.erase(GetKey(element));
	}

	ElementHandle Kit::Box(ElementHandle parent, std::string_view classes) {
		const ElementHandle element = mContext.CreateElement();
		AddClasses(element, classes);
		mContext.AppendChild(parent, element);
		return element;
	}

	ElementHandle Kit::Popup(std::string_view classes) {
		const ElementHandle element = mContext.CreateElement();
		AddClasses(element, classes);
		Restyle(element, [](ui::Style& style) {
			style.font = UISystem::GetDefaultFont();
			style.fontSize = ui::Length::Pixel(theme::kFontBody);
			style.color = theme::kText;
		});
		return element;
	}

	ElementHandle Kit::Label(ElementHandle parent, std::string_view text, std::string_view classes) {
		const ElementHandle element = Box(parent, classes);
		mContext.SetTextString(element, text);
		mContext.SetHoverable(element, false);
		return element;
	}

	ElementHandle Kit::Button(ElementHandle parent, std::string_view text, std::function<void()> onClick, std::string_view classes) {
		const ElementHandle element = Box(parent, classes);
		mContext.SetTextString(element, text);
		mContext.Events(element).onClick = std::move(onClick);
		return element;
	}

	ElementHandle Kit::Picture(ElementHandle parent, Icon icon, f32 size, Paint paint) {
		const ElementHandle element = Box(parent, "picture");
		if (icon != Icon::None)
			mContext.SetIcon(element, mIcons.Get(icon), size, ui::IconPalette::Tint(Paint::White()));
		mContext.SetTint(element, paint);
		mContext.SetHoverable(element, false);
		return element;
	}

	ElementHandle Kit::Field(ElementHandle parent, std::string_view text, std::function<void(std::string_view)> onCommit, std::string_view classes) {
		ui::Widgets::TextFieldDesc desc;
		desc.text = text;
		desc.font = UISystem::GetDefaultFont();
		desc.fontSizePx = theme::kFontBody;
		desc.onCommit = std::move(onCommit);
		const ElementHandle field = ui::Widgets::TextField(mContext, parent, desc);
		AddClasses(field, classes);
		return field;
	}

	ElementHandle Kit::Scroller(ElementHandle parent, std::string_view classes) {
		const ui::Widgets::ScrollViewParts parts = ui::Widgets::ScrollView(mContext, parent);
		AddClasses(parts.root, classes);
		return parts.viewport;
	}

	void Kit::Remove(ElementHandle& element) {
		if (mContext.IsAlive(element)) {
			mContext.SetVisible(element, false);
			mContext.DestroyElementNextUpdate(element);
		}
		element = {};
	}

	void Kit::AddClasses(ElementHandle element, std::string_view classes) {
		while (!classes.empty()) {
			const usize end = classes.find(' ');
			mContext.AddClass(element, StringHash(classes.substr(0, end)));
			classes = end == std::string_view::npos ? std::string_view() : classes.substr(end + 1);
		}
	}

	void Kit::SetClass(ElementHandle element, std::string_view name, bool on) {
		const StringHash hash(name);
		if (mContext.HasClass(element, hash) == on)
			return;
		if (on)
			mContext.AddClass(element, hash);
		else
			mContext.RemoveClass(element, hash);
	}

	void Kit::SetText(ElementHandle element, std::string_view text) {
		if (mContext.GetTextString(element) != text)
			mContext.SetTextString(element, text);
	}

	void Kit::SetShown(ElementHandle element, bool shown) {
		if (IsShown(element) != shown)
			mContext.SetVisible(element, shown);
	}

	bool Kit::IsShown(ElementHandle element) const {
		const ui::Element* found = mContext.GetElement(element);
		return found && HasFlag(found->flags, ui::ElementFlags::Visible);
	}

	void Kit::SetWidth(ElementHandle element, f32 width) {
		Restyle(element, [&](ui::Style& style) { style.width = ui::Length::Pixel(width); });
	}

	void Kit::SetHeight(ElementHandle element, f32 height) {
		Restyle(element, [&](ui::Style& style) { style.height = ui::Length::Pixel(height); });
	}

	void Kit::Place(ElementHandle element, f32 x, f32 y, f32 width, f32 height) {
		Restyle(element, [&](ui::Style& style) {
			style.position = ui::Position::Absolute;
			style.left = ui::Length::Pixel(x);
			style.top = ui::Length::Pixel(y);
			style.width = ui::Length::Pixel(width);
			style.height = ui::Length::Pixel(height);
		});
	}

	ui::Rect Kit::GetBox(ElementHandle element) const {
		const ui::Rect& box = mContext.GetLayout(element).borderBox;
		const f32 scale = GetScale();
		return {box.x / scale, box.y / scale, box.w / scale, box.h / scale};
	}

	Vec2 Kit::GetUnder(ElementHandle element) const {
		const ui::Rect& box = mContext.GetLayout(element).borderBox;
		return Vec2(box.x, box.y + box.h);
	}

	IconButton::IconButton(Kit& kit, ElementHandle parent, Icon icon, std::string_view tooltip, std::function<void()> onClick, const Look& look) : mKit(&kit), mLook(look), mIcon(icon) {
		mButton = kit.Box(parent, look.classes);
		mPicture = kit.Picture(mButton, icon, look.size, look.paint);
		SetTooltip(tooltip);
		kit.GetContext().Events(mButton).onClick = std::move(onClick);
	}

	void IconButton::SetIcon(Icon icon) {
		if (icon == mIcon)
			return;
		mIcon = icon;
		mKit->GetContext().SetIcon(mPicture, mKit->GetIcons().Get(icon), mLook.size, ui::IconPalette::Tint(Paint::White()));
	}

	void IconButton::SetOn(bool on) {
		if (on == mOn)
			return;
		mOn = on;
		Show();
	}

	void IconButton::SetEnabled(bool enabled) {
		if (enabled == mEnabled)
			return;
		mEnabled = enabled;
		Show();
	}

	void IconButton::SetTooltip(std::string_view text) {
		if (text == mTooltip)
			return;
		mTooltip = text;
		mKit->GetContext().SetTooltip(mButton, text);
	}

	void IconButton::Show() {
		mKit->SetClass(mButton, "icon-on", mOn);
		mKit->SetClass(mButton, "icon-off", !mEnabled);
		mKit->GetContext().SetTint(mPicture, !mEnabled ? theme::kTextDim : mOn ? mLook.lit : mLook.paint);
	}
}
