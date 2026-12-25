#include "Views/ValueControl.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace daw {
	ValueControl::ValueControl(Studio& studio, ElementHandle parent, std::string_view classes, std::unique_ptr<ValueSource> source) : Canvas(studio.GetKit(), parent, classes), mStudio(studio), mSource(std::move(source)) {}

	ValueControl::~ValueControl() {
		if (mStudio.GetValueTarget() == this)
			mStudio.SetValueTarget(nullptr);
		if (mStudio.GetDocument().GetDragOwner() == this)
			mStudio.GetDocument().EndDrag();
	}

	void ValueControl::SetSource(std::unique_ptr<ValueSource> source) {
		if (mStudio.GetDocument().GetDragOwner() == this)
			mStudio.GetDocument().EndDrag();
		mSource = std::move(source);
		mTextAge = 0;
		mMoving = false;
	}

	bool ValueControl::Refresh() {
		if (!mSource->Refresh())
			return false;
		const f64 value = mSource->GetLive();
		mPosition = (f32)params::ToPosition(mSource->GetSpec(), value);
		mDriver = mSource->GetDriver();
		if (mTextAge == 0 || value != mTextValue) {
			mText = mSource->Format(value);
			mTextValue = value;
			mTextAge = 40;
		}
		--mTextAge;
		return true;
	}

	void ValueControl::DrawMarks(Painter& painter, f32 x, f32 y) {
		if (mSource->IsOverridden())
			painter.Disc(x, y, 2.5f, theme::kTextDim);
		else if (mDriver == ParamDriver::Automation)
			painter.Disc(x, y, 2.5f, theme::kAutomation);
		else if (IsTaken())
			painter.Disc(x, y, 2.5f, theme::kAccent);

		using Mark = Mapper::Mark;
		const ParamRef* param = GetMapper().GetDevice() ? mSource->FindParam() : nullptr;
		const Mark mark = param ? GetMapper().GetMark(*param) : Mark::None;
		if (mark == Mark::None)
			return;
		const f32 strength = mark == Mark::Open ? (IsHovered() ? 0.8f : 0.35f) : 1.0f;
		painter.Fill(painter.GetArea(), WithAlpha(theme::kAccent, mark == Mark::Offered ? 0.3f : 0.12f * strength), theme::kRadius);
		if (mark != Mark::Mapped)
			painter.Frame(painter.GetArea(), WithAlpha(theme::kAccent, strength), 1.0f, theme::kRadius);
	}

	bool ValueControl::Offer() {
		const ParamRef* param = mSource->FindParam();
		return param && GetMapper().GetMark(*param) != Mapper::Mark::None && GetMapper().Offer(ParamRef(*param));
	}

	void ValueControl::SayTaken() {
		mStudio.Say(std::format("{} is controlled by {}", GetLabel(), mDriver == ParamDriver::Macro ? "a macro" : mDriver == ParamDriver::Modulator ? "a modulator" : "automation"));
	}

	void ValueControl::OnPress(Vec2 at) {
		mHeld = mEnabled && !Offer();
		if (!mHeld)
			return;
		mStudio.SetValueTarget(this);
		mLast = at;
		mHand = params::ToPosition(mSource->GetSpec(), mSource->GetValue());
		mMoving = false;
	}

	void ValueControl::OnDrag(Vec2 at) {
		if (!mHeld || (!mMoving && std::abs(at.y - mLast.y) < 2.0f))
			return;
		const bool first = !std::exchange(mMoving, true);
		if (first) {
			mLast = at;
			KeepMouse();
			if (mDriver == ParamDriver::Automation)
				mHand = params::ToPosition(mSource->GetSpec(), mSource->GetLive());
		}
		const f64 speed = HasFlag(GetMods(), KeyMod::Shift) ? 0.1 : 1.0;
		mHand = std::clamp(mHand + (f64)(mLast.y - at.y) / kTravel * speed, 0.0, 1.0);
		mLast = at;
		if (!mSource->Drag(this, params::FromPosition(mSource->GetSpec(), mHand)) && first)
			SayTaken();
	}

	void ValueControl::OnRelease() {
		if (std::exchange(mMoving, false) && mStudio.GetDocument().GetDragOwner() == this)
			mStudio.GetDocument().EndDrag();
	}

	void ValueControl::OnDoubleClick(Vec2) {
		if (mHeld && !mSource->Reset())
			SayTaken();
	}

	bool ValueControl::OnWheel(Vec2 notches, Vec2) {
		if (!mEnabled || notches.y == 0.0f || (!wheels && !HasFlag(GetMods(), KeyMod::Ctrl)))
			return false;
		const ParamSpec& spec = mSource->GetSpec();
		f64 value = 0.0;
		if (spec.IsStepped())
			value = mSource->GetValue() + (notches.y > 0.0f ? 1.0 : -1.0);
		else
			value = params::FromPosition(spec, std::clamp(params::ToPosition(spec, mSource->GetValue()) + notches.y * (HasFlag(GetMods(), KeyMod::Shift) ? 0.002 : 0.02), 0.0, 1.0));
		if (!mSource->Set(params::Clamp(spec, value), true))
			SayTaken();
		return true;
	}

	void ValueControl::StartTyping() {
		mStudio.GetEntry().Open(GetElement(), GetTextBox(), mSource->Format(mSource->GetValue()), mLife.Guard([this](std::string_view typed) {
			const std::optional<f64> value = mSource->Parse(std::string(typed));
			if (!value)
				mStudio.Say(std::format("\"{}\" isn't a value for {}", typed, GetLabel()));
			else if (!mSource->Set(params::Clamp(mSource->GetSpec(), *value)))
				SayTaken();
		}));
	}

	void ValueControl::OnRightClick(Vec2) {
		if (!mEnabled)
			return;
		std::vector<ui::Widgets::MenuItem> items;
		ui::Widgets::MenuItem type;
		type.label = "Enter Value...";
		type.onSelect = [this] { StartTyping(); };
		items.push_back(type);
		ui::Widgets::MenuItem reset;
		reset.label = "Reset to Default";
		reset.onSelect = [this] {
			if (!mSource->Reset())
				SayTaken();
		};
		items.push_back(reset);
		mSource->FillMenu(items);
		if (onMenu)
			onMenu(items);
		mStudio.OpenMenu(mLife, std::move(items));
	}

	void Knob::Draw(Painter& painter) {
		if (!Refresh())
			return;
		constexpr f32 kRing = 3.0f;
		constexpr f32 kFrom = 0.3375f;
		constexpr f32 kTo = 1.1625f;

		const f32 radius = std::clamp((painter.GetHeight() - 36.0f) / 2.0f, 7.0f, 18.0f);
		const f32 arc = 0.84f * radius;
		const f32 x = painter.GetWidth() / 2.0f;
		const f32 y = 17.0f + radius;
		const bool lit = IsLit();
		painter.Text({0.0f, 0.0f, painter.GetWidth(), 15.0f}, GetLabel(), {.size = theme::kFontCaption, .paint = lit ? GetAccent() : theme::kTextMuted}, Align::Center);

		const auto turn = [&](f32 position) { return kFrom + (kTo - kFrom) * position; };
		const f32 at = turn(GetPosition());
		const f32 origin = turn(GetOrigin());
		Paint paint = mPaint.a > 0.0f ? mPaint : theme::kKnobValue;
		if (!IsEnabled())
			paint = theme::kButton;
		else if (lit)
			paint = GetAccent();
		else if (IsHovered())
			paint = Mix(paint, theme::kText, 0.5f);
		painter.Arc(x, y, arc, kFrom, kTo, kRing, theme::kKnobTrack);
		if (std::abs(at - origin) > 0.002f)
			painter.Arc(x, y, arc, std::min(at, origin), std::max(at, origin), kRing, paint);
		const f32 angle = at * 2.0f * std::numbers::pi_v<f32>;
		const Vec2 direction(std::cos(angle), std::sin(angle));
		const Vec2 center(x, y);
		painter.Line(center + direction * (arc * 0.15f), center + direction * (arc + kRing / 2.0f), 2.0f, paint);
		DrawMarks(painter, x - radius, y - radius + 3.0f);

		painter.Text({0.0f, painter.GetHeight() - 17.0f, painter.GetWidth(), 17.0f}, GetText(), {.size = theme::kFontCaption, .paint = IsEnabled() ? theme::kText : theme::kTextDim}, Align::Center);
	}

	void ValueBox::Draw(Painter& painter) {
		if (!Refresh())
			return;
		const ui::Rect area = painter.GetArea();
		const bool lit = IsLit();
		painter.Fill(area, theme::kWell, theme::kRadius);
		if (mFilled && IsEnabled()) {
			const f32 from = std::min(GetOrigin(), GetPosition()) * area.w;
			const f32 to = std::max(GetOrigin(), GetPosition()) * area.w;
			painter.Fill({from, 0.0f, std::max(to - from, 1.0f), area.h}, lit ? theme::kValueFillActive : theme::kValueFill, theme::kRadius);
		}
		painter.Frame(area, lit ? GetAccent() : IsHovered() && IsEnabled() ? theme::kBorderStrong : theme::kBorder, 1.0f, theme::kRadius);
		const TextLook look = {.size = theme::kFontCaption, .paint = IsEnabled() ? theme::kText : theme::kTextDim};
		if (mCaption.empty()) {
			painter.Text({3.0f, 0.0f, area.w - 6.0f, area.h}, GetText(), look, Align::Center);
		} else {
			painter.Text({5.0f, 0.0f, area.w - 10.0f, area.h}, mCaption, {.size = theme::kFontCaption, .paint = theme::kTextMuted});
			painter.Text({5.0f, 0.0f, area.w - 10.0f, area.h}, GetText(), look, Align::End);
		}
		DrawMarks(painter, 4.0f, 4.0f);
	}

	void ChoiceBox::Draw(Painter& painter) {
		if (!Refresh())
			return;
		const ui::Rect area = painter.GetArea();
		painter.Fill(area, IsEnabled() && IsPressed() ? theme::kPressed : IsHovered() ? theme::kHover : theme::kRaised, theme::kRadius);
		painter.Frame(area, IsLit() ? GetAccent() : theme::kBorder, 1.0f, theme::kRadius);
		painter.Text({6.0f, 0.0f, area.w - 20.0f, area.h}, GetText(), {.size = theme::kFontCaption, .paint = theme::kText});
		painter.Icon(Icon::CaretDown, area.w - 9.0f, area.h / 2.0f, 10.0f, theme::kTextMuted);
		DrawMarks(painter, 4.0f, 4.0f);
	}

	void ChoiceBox::OnPress(Vec2 at) {
		ValueControl::OnPress(at);
		mArmed = IsHeld();
	}

	void ChoiceBox::OnRelease() {
		const Vec2 at = GetMouse();
		if (!std::exchange(mArmed, false) || at.x < 0.0f || at.y < 0.0f || at.x >= GetWidth() || at.y >= GetHeight())
			return;
		std::vector<ui::Widgets::MenuItem> items;
		const ParamSpec& spec = GetSource().GetSpec();
		const usize current = (usize)std::max(std::lround(GetSource().GetValue() - spec.minimum), 0l);
		for (usize i = 0; i < spec.choices.size(); ++i) {
			ui::Widgets::MenuItem item;
			item.label = spec.choices[i];
			item.checked = i == current;
			item.onSelect = [this, value = spec.minimum + (f64)i] { GetSource().Set(value); };
			items.push_back(std::move(item));
		}
		mStudio.OpenMenu(mLife, mStudio.GetKit().GetUnder(GetElement()), std::move(items));
	}

	void SwitchBox::Draw(Painter& painter) {
		if (!Refresh())
			return;
		const ui::Rect area = painter.GetArea();
		const bool on = GetPosition() > 0.5f;
		painter.Fill(area, on ? (IsHovered() ? theme::kAccentHover : theme::kAccent) : IsHovered() ? theme::kHover : theme::kRaised, theme::kRadius);
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
		painter.Text({4.0f, 0.0f, area.w - 8.0f, area.h}, GetLabel(), {.size = theme::kFontCaption, .paint = on ? theme::kTextDark : theme::kTextMuted}, Align::Center);
		DrawMarks(painter, 4.0f, 4.0f);
	}

	void SwitchBox::OnPress(Vec2) {
		if (IsEnabled() && !Offer() && !GetSource().Set(GetSource().GetValue() > 0.5 ? 0.0 : 1.0))
			mStudio.Say(std::format("{} is controlled by a macro/modulator", GetLabel()));
	}

	std::unique_ptr<ValueControl> MakeControl(Studio& studio, ElementHandle parent, const ParamRef& param) {
		std::unique_ptr<ParamSource> source = std::make_unique<ParamSource>(studio, param);
		source->Refresh();
		switch (source->GetSpec().unit) {
		case ParamUnit::Choice:
			return std::make_unique<ChoiceBox>(studio, parent, std::move(source));
		case ParamUnit::Switch:
			return std::make_unique<SwitchBox>(studio, parent, std::move(source));
		default:
			return std::make_unique<Knob>(studio, parent, std::move(source));
		}
	}
}
