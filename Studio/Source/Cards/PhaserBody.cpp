#include "Cards/PhaserBody.h"

#include "Cards/FrequencyGrid.h"
#include "Devices/DeviceTypes.h"

#include <algorithm>
#include <cmath>

namespace daw {
	namespace {
		constexpr f64 kShownDb = 24.0;
	}

	std::unique_ptr<Knob> PhaserBody::MakeKnob(ElementHandle parent, ParamKey key, const char* label, const char* tooltip, std::string_view classes) {
		std::unique_ptr<Knob> made = std::make_unique<Knob>(mStudio, parent, std::make_unique<ParamSource>(mStudio, GetParam(key)), classes);
		made->SetLabel(label);
		GetContext().SetTooltip(made->GetElement(), tooltip);
		return made;
	}

	std::unique_ptr<ChoiceBox> PhaserBody::MakeChoice(ElementHandle parent, ParamKey key, const char* tooltip) {
		std::unique_ptr<ChoiceBox> made = std::make_unique<ChoiceBox>(mStudio, parent, std::make_unique<ParamSource>(mStudio, GetParam(key)), "value-box phaser-choice");
		GetContext().SetTooltip(made->GetElement(), tooltip);
		return made;
	}

	PhaserBody::PhaserBody(Studio& studio, ElementHandle parent, DeviceID device) : CardBody(studio, device) {
		const ElementHandle all = mKit.Box(parent, "row-top fill");
		const auto box = [&](ElementHandle where, ParamKey key, const char* caption, const char* tooltip) {
			std::unique_ptr<ValueBox> made = std::make_unique<ValueBox>(studio, where, std::make_unique<ParamSource>(studio, GetParam(key)));
			made->SetCaption(caption);
			GetContext().SetTooltip(made->GetElement(), tooltip);
			return made;
		};

		const ElementHandle main = mKit.Box(all, "phaser-main");
		Keep(MakeKnob(main, phaser::Poles, "Poles", "Number of notches"));
		const ElementHandle middle = mKit.Box(main, "phaser-pair");
		std::unique_ptr<ChoiceBox> spacing = std::make_unique<ChoiceBox>(studio, middle, std::make_unique<ParamSource>(studio, GetParam(phaser::Spacing)));
		GetContext().SetTooltip(spacing->GetElement(), "Earth: all sections at 1 frequency, Color = sharpness (warm)\nSpace: sections on harmonics, evenly spaced notches (metallic)");
		Keep(std::move(spacing));
		mKit.Box(middle, "gap-small");
		mColor = box(middle, phaser::Color, "Color", "Sharpness of the notches (only Earth)");
		Keep(MakeKnob(main, phaser::DryWet, "Dry/Wet", "Dry/wet mix (also sets depth of the notches)"));

		const ElementHandle center = mKit.Box(all, "column fill");
		mField = std::make_unique<Field>(*this, center);
		const ElementHandle below = mKit.Box(center, "phaser-below");
		Keep(box(mKit.Box(below, "phaser-half"), phaser::Frequency, "Freq", "Center of the sweep"));
		mKit.Box(below, "gap-small");
		Keep(box(mKit.Box(below, "phaser-half"), phaser::Feedback, "Feed", "Feedback (adds resonance)"));

		const ElementHandle envelope = mKit.Box(all, "phaser-column");
		Keep(MakeKnob(envelope, phaser::EnvelopeAmount, "Envelope", "Frequency shift by input level (up/down)"));
		Keep(MakeKnob(envelope, phaser::EnvelopeAttack, "Attack", "Attack of the input envelope"));
		Keep(MakeKnob(envelope, phaser::EnvelopeRelease, "Release", "Release of the input envelope"));

		const ElementHandle lfo = mKit.Box(all, "phaser-column");
		const auto row = [&] {
			const ElementHandle made = mKit.Box(lfo, "phaser-row");
			return made;
		};
		const ElementHandle first = row();
		Keep(MakeKnob(first, phaser::LFOAmount, "LFO", "Range of the sweep", "knob-tall"));
		Keep(MakeChoice(first, phaser::LFOShape, "Shape of the sweep"));
		const ElementHandle second = row();
		mRate = MakeKnob(second, phaser::LFORate, "Rate", "Sweeps per second", "knob-tall");
		mDivision = std::make_unique<ChoiceBox>(studio, second, std::make_unique<ParamSource>(studio, GetParam(phaser::LFODivision)), "value-box phaser-division");
		GetContext().SetTooltip(mDivision->GetElement(), "Length of a sweep");
		Keep(MakeChoice(second, phaser::LFOSync, "Free rate/synced to the song"));
		const ElementHandle third = row();
		mPhase = MakeKnob(third, phaser::LFOPhase, "Phase", "Phase offset of the right channel", "knob-tall");
		mSpin = MakeKnob(third, phaser::LFOSpin, "Spin", "Rate offset of the right channel", "knob-tall");
		mStereo = MakeChoice(third, phaser::LFOStereo, "Phase: same rate, right channel offset\nSpin: different rates (not when synced)");
	}

	void PhaserBody::Update(const Device& device) {
		mValues = GetLiveValues(device);
		const bool synced = mValues[phaser::LFOSync] > 0.5;
		const bool spins = !synced && std::lround(mValues[phaser::LFOStereo]) == phaser::StereoSpin;
		mColor->SetEnabled(std::lround(mValues[phaser::Spacing]) == phaser::Earth);
		mKit.SetShown(mRate->GetElement(), !synced);
		mKit.SetShown(mDivision->GetElement(), synced);
		mKit.SetShown(mPhase->GetElement(), !spins);
		mKit.SetShown(mSpin->GetElement(), spins);
		mKit.SetShown(mStereo->GetElement(), !synced);
		if (std::shared_ptr<PhaserMonitor> monitor = Watch<PhaserMonitor>())
			mMonitor = std::move(monitor);
	}

	void PhaserBody::Field::Draw(Painter& painter) {
		if (mBody.mValues.empty())
			return;
		const ui::Rect area = painter.GetArea();
		const LogAxis axis = GetAxis();
		painter.Fill(area, theme::kGraphGround, theme::kRadius);
		painter.PushClip(area);
		DrawFrequencyGrid(painter, axis, 0.0f, area.h);

		std::array<f64, 2> centers;
		for (usize side = 0; side < 2; ++side)
			centers[side] = mBody.mMonitor ? mBody.mMonitor->frequency[side].load(std::memory_order_relaxed) : mBody.mValues[phaser::Frequency];
		const usize count = (usize)std::max(area.w / 1.5f, 2.0f) + 1;
		std::vector<f64> frequencies(count);
		std::vector<f32> response(count);
		for (usize i = 0; i < count; ++i)
			frequencies[i] = axis.ToValue(axis.length * (f64)i / (f64)(count - 1));
		std::vector<f64> values = mBody.mValues;
		for (usize side = 2; side-- > 0;) {
			values[phaser::Frequency] = std::clamp(centers[side], phaser::kMinFrequency, phaser::kMaxFrequency);
			phaser::GetResponseDb(values, mBody.mEngine.GetSampleRate(), frequencies, response);
			std::vector<Vec2> points(count);
			for (usize i = 0; i < count; ++i)
				points[i] = Vec2((f32)i * area.w / (f32)(count - 1), area.h * 0.28f - (f32)(std::clamp((f64)response[i], -kShownDb * 1.5, kShownDb) / kShownDb) * area.h * 0.5f);
			painter.Lines(points, side == 0 ? 1.5f : 1.0f, WithAlpha(theme::kGraphCool, side == 0 ? 0.75f : 0.3f));
		}

		const Vec2 handle((f32)axis.ToPosition(mBody.mValues[phaser::Frequency]), ToY(mBody.mValues[phaser::Feedback]));
		painter.Vertical(handle.x, 0.0f, area.h, WithAlpha(theme::kAccent, 0.25f));
		painter.Horizontal(handle.y, 0.0f, area.w, WithAlpha(theme::kAccent, 0.25f));
		painter.Ring(handle.x, handle.y, 6.0f, 2.0f, IsHovered() ? theme::kAccentHover : theme::kAccent);
		painter.PopClip();
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
		if (IsHovered() && !IsPressed())
			SetHint("Left/right: frequency, up/down: feedback");
	}

	void PhaserBody::Field::OnPress(Vec2 at) {
		mBody.mWorkspace.area = Area::Devices;
		mHand = Vec2(at.x / std::max(GetWidth(), 1.0f), 1.0f - at.y / std::max(GetHeight(), 1.0f));
		mLast = at;
		OnDrag(at);
	}

	void PhaserBody::Field::OnDrag(Vec2 at) {
		const f32 speed = HasFlag(GetMods(), KeyMod::Shift) ? 0.2f : 1.0f;
		mHand.x += (at.x - mLast.x) / std::max(GetWidth(), 1.0f) * speed;
		mHand.y -= (at.y - mLast.y) / std::max(GetHeight(), 1.0f) * speed;
		mLast = at;
		const LogAxis axis = GetAxis();
		const f64 frequency = std::clamp(axis.ToValue(mHand.x * axis.length), phaser::kMinFrequency, phaser::kMaxFrequency);
		mBody.mSession.GetControls().Drag(this, "Phaser: Frequency and Feedback", {{mBody.GetParam(phaser::Frequency), frequency}, {mBody.GetParam(phaser::Feedback), std::clamp((f64)mHand.y, 0.0, 1.0) * kMost}});
	}

	void PhaserBody::Field::OnRelease() {
		if (mBody.mDocument.GetDragOwner() == this)
			mBody.mDocument.EndDrag();
	}

	void PhaserBody::Field::OnDoubleClick(Vec2) {
		const std::vector<ParamSpec>& params = FindDeviceType("Phaser")->params;
		mBody.mSession.GetControls().Set("Phaser: Frequency and Feedback", {{mBody.GetParam(phaser::Frequency), params[phaser::Frequency].initial}, {mBody.GetParam(phaser::Feedback), params[phaser::Feedback].initial}});
	}
}
