#include "Cards/ModulatorBody.h"

#include "Devices/Modulator.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <random>

namespace daw {
	namespace {
		constexpr const char* kCurveNames[modulator::StepCurveCount] = {"Silent", "Hold", "Ramp Up", "Ramp Down", "Rises Late", "Falls Early", "Triangle", "Hump", "Pulse", "Double", "Stairs Up", "Stairs Down"};
		constexpr f64 kSnapSteps = 8.0;

		void DrawCurve(Painter& painter, u32 curve, const ui::Rect& box, f32 height, f32 width, Paint paint) {
			constexpr usize kPoints = 24;
			std::array<Vec2, kPoints + 1> points;
			for (usize i = 0; i <= kPoints; ++i) {
				const f64 position = (f64)i / kPoints;
				const f32 level = (f32)modulator::GetStepCurve(curve, std::min(position, 0.9999)) * height;
				points[i] = Vec2(box.x + box.w * (f32)position, box.y + box.h * (1.0f - level));
			}
			painter.Lines(points, width, paint);
		}
	}

	ModulatorBody::ModulatorBody(Studio& studio, ElementHandle parent, DeviceID device) : CardBody(studio, device) {
		const ElementHandle head = mKit.Box(parent, "card-tools");
		const auto choice = [&](ElementHandle where, ParamKey key, std::string_view classes, const char* tooltip) {
			std::unique_ptr<ChoiceBox> made = std::make_unique<ChoiceBox>(studio, where, std::make_unique<ParamSource>(studio, GetParam(key)), classes);
			GetContext().SetTooltip(made->GetElement(), tooltip);
			return made;
		};
		const auto toggle = [&](ParamKey key, const char* tooltip) {
			std::unique_ptr<SwitchBox> made = std::make_unique<SwitchBox>(studio, head, std::make_unique<ParamSource>(studio, GetParam(key)), "value-box modulator-switch");
			GetContext().SetTooltip(made->GetElement(), tooltip);
			Keep(std::move(made));
		};
		Keep(choice(head, modulator::Mode, "value-box modulator-mode", "LFO: 1 shape per lane\nPerformer: 1 curve per step\nStepper: 1 level per step"));
		toggle(modulator::Sync, "Sync the cycle to the song");
		mDivision = choice(head, modulator::Division, "value-box modulator-rate", "Length of a cycle");
		mRate = std::make_unique<ValueBox>(studio, head, std::make_unique<ParamSource>(studio, GetParam(modulator::Rate)), "value-box modulator-rate");
		toggle(modulator::Restart, "Restart the cycle on notes/playback start/jumps");
		mKit.Box(head, "fill");
		mMap = mKit.Button(head, "Map", [this] {
			Mapper& mapper = mSession.GetMapper();
			if (mapper.GetDevice() == GetDevice())
				mapper.Stop();
			else
				mapper.Start(GetDevice());
		}, "button small-button");
		GetContext().SetTooltip(mMap, "Click controls to add them as targets.\nEsc to finish");
		mTargets = mKit.Button(head, "", [this] { mLinks.Open(mTargets, GetDevice()); }, "button small-button");
		GetContext().SetTooltip(mTargets, "Targets + ranges");

		const ElementHandle middle = mKit.Box(parent, "row-top fill");
		const ElementHandle side = mKit.Box(middle, "modulator-side");
		mShapes[0] = choice(side, modulator::ShapeA, "value-box modulator-shape", "Shape of the upper lane");
		mShapes[1] = choice(side, modulator::ShapeB, "value-box modulator-shape", "Shape of the lower lane");
		mPalette = std::make_unique<Palette>(*this, side);
		const ElementHandle tools = mKit.Box(side, "modulator-tools");
		mSteps = std::make_unique<ValueBox>(studio, tools, std::make_unique<ParamSource>(studio, GetParam(modulator::Steps)), "value-box modulator-steps");
		GetContext().SetTooltip(mSteps->GetElement(), "Steps per cycle");
		mSnap = mKit.Button(tools, "1/8", [this] { SetSetting("snap", GetSetting("snap", 0.0) > 0.5 ? 0.0 : 1.0); }, "button modulator-snap");
		GetContext().SetTooltip(mSnap, "Snap drawn heights to 1/8");
		IconButton(mKit, tools, Icon::Dice, "New random pattern", [this] { Roll(); }, {.size = 13.0f, .classes = "tool-button"});
		const ElementHandle lanes = mKit.Box(middle, "column fill");
		for (u32 lane = 0; lane < mLanes.size(); ++lane)
			mLanes[lane] = std::make_unique<Lane>(*this, lanes, lane);

		const ElementHandle knobs = mKit.Box(parent, "modulator-knobs");
		for (const auto& [key, label, tooltip] : std::initializer_list<std::tuple<ParamKey, const char*, const char*>>{
				 {modulator::XFade, "A / B", "Crossfade from the upper lane to the lower one"},
				 {modulator::Depth, "Depth", "Strength of the modulation"},
				 {modulator::Offset, "Offset", "Added to the modulation"},
				 {modulator::Glide, "Glide", "Smooths steps"},
				 {modulator::Phase, "Phase", "Start position in the cycle"},
				 {modulator::Attack, "Attack", "Envelope started by notes"},
				 {modulator::Decay, "Decay", "Envelope started by notes"},
				 {modulator::Envelope, "Envelope", "Strength of the envelope"}}) {
			std::unique_ptr<Knob> knob = std::make_unique<Knob>(studio, knobs, std::make_unique<ParamSource>(studio, GetParam(key)), "knob-narrow");
			knob->SetLabel(label);
			GetContext().SetTooltip(knob->GetElement(), tooltip);
			Keep(std::move(knob));
		}
	}

	void ModulatorBody::Update(const Device& device) {
		mValues = GetLiveValues(device);
		mPattern = *device.GetModulator();
		const u32 mode = GetMode();
		const bool synced = mValues[modulator::Sync] > 0.5;
		mKit.SetShown(mDivision->GetElement(), synced);
		mKit.SetShown(mRate->GetElement(), !synced);
		for (const std::unique_ptr<ChoiceBox>& shape : mShapes)
			mKit.SetShown(shape->GetElement(), mode == modulator::LFO);
		mKit.SetShown(mPalette->GetElement(), mode == modulator::Performer);
		mKit.SetShown(mSnap, mode != modulator::LFO);
		mKit.SetClass(mSnap, "button-on", GetSetting("snap", 0.0) > 0.5);

		const bool mapping = mSession.GetMapper().GetDevice() == GetDevice();
		mKit.SetClass(mMap, "button-on", mapping);
		mKit.SetText(mTargets, std::format("Moves {}", mPattern.targets.size()));
		mLinks.Update();
		for (const std::unique_ptr<Lane>& lane : mLanes)
			lane->Update();
	}

	void ModulatorBody::Roll() {
		static std::mt19937 sRandom(std::random_device{}());
		std::uniform_real_distribution<f32> level(0.0f, 1.0f);
		const u32 mode = GetMode();
		if (mode == modulator::LFO) {
			std::uniform_int_distribution<u32> shape(0, modulator::Random);
			mDocument.Apply("Roll Pattern", [&](Draft& draft) {
				Device& device = *draft.EditDevice(GetDevice());
				device.values[modulator::ShapeA] = shape(sRandom);
				device.values[modulator::ShapeB] = shape(sRandom);
				device.GetModulator()->seed = (u32)sRandom();
			});
			return;
		}
		std::uniform_int_distribution<u32> curve(0, modulator::StepCurveCount - 1);
		mDocument.Apply("Roll Pattern", [&](Draft& draft) {
			for (ModulatorLane& lane : draft.EditDevice(GetDevice())->GetModulator()->lanes) {
				for (u32 step = 0; step < GetSteps(); ++step) {
					if (mode == modulator::Stepper) {
						lane.levels[step] = level(sRandom);
					} else {
						lane.curves[step] = (u8)curve(sRandom);
						lane.heights[step] = 0.5f + 0.5f * level(sRandom);
					}
				}
			}
		});
	}

	void ModulatorBody::Lane::Update() {
		for (const InputEvent& event : Input::GetFrameEvents()) {
			if (event.type == InputEventType::MouseDown && event.button == MouseButton::Right && IsHovered() && mBody.GetMode() == modulator::Performer) {
				mRight = true;
				Begin(GetMouse(), true);
			} else if (event.type == InputEventType::MouseUp && event.button == MouseButton::Right && std::exchange(mRight, false)) {
				End();
			}
		}
		if (mRight)
			Paint(GetMouse());
	}

	void ModulatorBody::Lane::OnPress(Vec2 at) {
		mBody.mWorkspace.area = Area::Devices;
		if (mBody.GetMode() != modulator::LFO)
			Begin(at, HasFlag(GetMods(), KeyMod::Shift));
	}

	void ModulatorBody::Lane::Begin(Vec2 at, bool heightsOnly) {
		mHeightsOnly = heightsOnly;
		mPainted = mBody.mPattern.lanes[mIndex];
		mLast = at;
		Paint(at);
	}

	void ModulatorBody::Lane::Paint(Vec2 at) {
		if (!mLast)
			return;
		const u32 steps = mBody.GetSteps();
		const u32 mode = mBody.GetMode();
		const f32 cell = std::max(GetWidth(), 1.0f) / (f32)steps;
		const auto toStep = [&](f32 x) { return (i32)std::clamp(std::floor(x / cell), 0.0f, (f32)steps - 1.0f); };
		const i32 from = toStep(mLast->x);
		const i32 to = toStep(at.x);
		for (i32 step = std::min(from, to); step <= std::max(from, to); ++step) {
			const f32 part = from == to ? 1.0f : (f32)(step - from) / (f32)(to - from);
			f64 level = std::clamp(1.0 - (mLast->y + (at.y - mLast->y) * part) / std::max(GetHeight(), 1.0f), 0.0, 1.0);
			if (mBody.GetSetting("snap", 0.0) > 0.5)
				level = std::round(level * kSnapSteps) / kSnapSteps;
			if (mode == modulator::Stepper) {
				mPainted.levels[(usize)step] = (f32)level;
			} else {
				mPainted.heights[(usize)step] = (f32)level;
				if (!mHeightsOnly)
					mPainted.curves[(usize)step] = (u8)mBody.GetBrush();
			}
		}
		mLast = at;
		mBody.mDocument.Drag(this, "Draw Pattern", [&](Draft& draft) { draft.EditDevice(mBody.GetDevice())->GetModulator()->lanes[mIndex] = mPainted; });
	}

	void ModulatorBody::Lane::End() {
		mLast.reset();
		if (mBody.mDocument.GetDragOwner() == this)
			mBody.mDocument.EndDrag();
	}

	void ModulatorBody::Lane::DrawSteps(Painter& painter, u32 steps) {
		const ModulatorLane& lane = mBody.mPattern.lanes[mIndex];
		const f32 height = painter.GetHeight();
		const f32 cell = painter.GetWidth() / (f32)steps;
		const bool levels = mBody.GetMode() == modulator::Stepper;
		for (u32 step = 0; step < steps; ++step) {
			const f32 x = cell * (f32)step;
			if (step > 0)
				painter.Vertical(x, 0.0f, height, step % 4 == 0 ? theme::kGridBar : theme::kGridSub);
			const f32 level = levels ? lane.levels[step] : lane.heights[step];
			const f32 top = height * (1.0f - level);
			if (levels) {
				painter.Fill({x + 1.0f, top, cell - 2.0f, height - top}, WithAlpha(theme::kAccentMuted, 0.6f));
				painter.Fill({x + 1.0f, std::min(top, height - 2.0f), cell - 2.0f, 2.0f}, theme::kGraphCurve);
				continue;
			}
			painter.Horizontal(top, x + 1.0f, x + cell - 1.0f, theme::kAccentMuted);
			DrawCurve(painter, lane.curves[step], {x, 2.0f, cell, height - 4.0f}, level, 1.5f, theme::kGraphCurve);
			if (step + 1 < steps) {
				const auto toY = [&](f64 value) { return height - 2.0f - (f32)value * (height - 4.0f); };
				const f64 end = modulator::GetStepCurve(lane.curves[step], 0.9999) * level;
				const f64 next = modulator::GetStepCurve(lane.curves[step + 1], 0.0) * lane.heights[step + 1];
				painter.Line(Vec2(x + cell, toY(end)), Vec2(x + cell, toY(next)), 1.0f, WithAlpha(theme::kGraphCurve, 0.35f));
			}
		}
	}

	void ModulatorBody::Lane::Draw(Painter& painter) {
		if (mBody.mValues.empty())
			return;
		const ui::Rect area = painter.GetArea();
		painter.Fill(area, theme::kGraphGround, theme::kRadius);
		painter.PushClip(area);
		if (mBody.GetMode() != modulator::LFO) {
			DrawSteps(painter, mBody.GetSteps());
		} else {
			for (u32 quarter = 1; quarter < 4; ++quarter)
				painter.Vertical(area.w * (f32)quarter / 4.0f, 0.0f, area.h, theme::kGridBar);
			const usize count = (usize)std::max(area.w, 2.0f) + 1;
			std::vector<Vec2> points(count);
			for (usize i = 0; i < count; ++i) {
				const f64 position = std::min((f64)i / (f64)(count - 1), 0.9999);
				points[i] = Vec2((f32)i, area.h - 3.0f - (f32)modulator::GetLane(mBody.mValues, mBody.mPattern, mIndex, position) * (area.h - 6.0f));
			}
			painter.Lines(points, 1.5f, theme::kGraphCurve);
		}
		if (const ModulatorRuntime* runtime = mBody.mEngine.GetRuntime().FindModulator(mBody.GetDevice())) {
			painter.Vertical((f32)runtime->phase.load(std::memory_order_relaxed) * area.w, 0.0f, area.h, theme::kPlayhead);
			painter.Horizontal(area.h * (1.0f - (f32)runtime->level.load(std::memory_order_relaxed)), 0.0f, area.w, WithAlpha(theme::kAccent, 0.35f));
		}
		painter.PopClip();
		const f64 fade = mBody.mValues[modulator::XFade] / 100.0;
		if (const f64 used = mIndex == 0 ? 1.0 - fade : fade; used < 1.0)
			painter.Fill(area, WithAlpha(theme::kDevice, (f32)(1.0 - used) * 0.55f), theme::kRadius);
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
		painter.Text({5.0f, 3.0f, 14.0f, 13.0f}, mIndex == 0 ? "A" : "B", {.size = theme::kFontCaption, .paint = theme::kTextMuted, .weight = 600});
		if (IsHovered() && !mLast && mBody.GetMode() == modulator::Performer)
			SetHint("Draw to set step height + the curve selected on the left (Shift/right button: only height)");
	}

	void ModulatorBody::Palette::Draw(Painter& painter) {
		const f32 width = painter.GetWidth() / (f32)kColumns;
		const f32 height = painter.GetHeight() / (f32)kRows;
		const Vec2 mouse = GetMouse();
		const u32 brush = mBody.GetBrush();
		for (u32 curve = 0; curve < modulator::StepCurveCount; ++curve) {
			const ui::Rect cell((f32)(curve % kColumns) * width, (f32)(curve / kColumns) * height, width - 2.0f, height - 2.0f);
			const bool over = IsHovered() && cell.Contains(mouse);
			painter.Fill(cell, theme::kGraphGround, theme::kRadius);
			painter.Frame(cell, curve == brush ? theme::kAccent : over ? theme::kBorderStrong : theme::kBorder, 1.0f, theme::kRadius);
			DrawCurve(painter, curve, {cell.x + 3.0f, cell.y + 3.0f, cell.w - 6.0f, cell.h - 6.0f}, 1.0f, 1.2f, curve == brush ? theme::kAccent : theme::kGraphCool);
			if (over)
				SetHint(kCurveNames[curve]);
		}
	}

	void ModulatorBody::Palette::OnPress(Vec2 at) {
		const u32 column = (u32)std::clamp(at.x / GetWidth() * (f32)kColumns, 0.0f, (f32)kColumns - 1.0f);
		const u32 row = (u32)std::clamp(at.y / GetHeight() * (f32)kRows, 0.0f, (f32)kRows - 1.0f);
		mBody.SetSetting("brush", std::min(row * kColumns + column, (u32)modulator::StepCurveCount - 1));
	}
}
