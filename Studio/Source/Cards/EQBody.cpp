#include "Cards/EQBody.h"

#include "Cards/FrequencyGrid.h"
#include "Devices/DeviceTypes.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kHandle = 8.0f;
		constexpr f32 kReach = 11.0f;
		constexpr f32 kSpectrumDb = 90.0f;
		constexpr f32 kSlotGap = 3.0f;
		constexpr f32 kSlotTop = 20.0f;

		constexpr const char* kSetNames[3][2] = {{"A", "B"}, {"L", "R"}, {"M", "S"}};

		void DrawShape(Painter& painter, u32 type, const ui::Rect& box, Paint paint) {
			const auto at = [&](f32 x, f32 y) { return Vec2(box.x + box.w * x, box.y + box.h * y); };
			std::vector<Vec2> points;
			switch (type) {
			case eqeight::LowCut48:
				points = {at(0.18f, 1.0f), at(0.36f, 0.3f), at(1.0f, 0.3f)};
				break;
			case eqeight::LowCut12:
				points = {at(0.0f, 1.0f), at(0.5f, 0.3f), at(1.0f, 0.3f)};
				break;
			case eqeight::LowShelf:
				points = {at(0.0f, 0.15f), at(0.3f, 0.15f), at(0.65f, 0.6f), at(1.0f, 0.6f)};
				break;
			case eqeight::Bell:
				points = {at(0.0f, 0.75f), at(0.25f, 0.7f), at(0.4f, 0.25f), at(0.5f, 0.15f), at(0.6f, 0.25f), at(0.75f, 0.7f), at(1.0f, 0.75f)};
				break;
			case eqeight::Notch:
				points = {at(0.0f, 0.25f), at(0.35f, 0.25f), at(0.5f, 1.0f), at(0.65f, 0.25f), at(1.0f, 0.25f)};
				break;
			case eqeight::HighShelf:
				points = {at(0.0f, 0.6f), at(0.35f, 0.6f), at(0.7f, 0.15f), at(1.0f, 0.15f)};
				break;
			case eqeight::HighCut12:
				points = {at(0.0f, 0.3f), at(0.5f, 0.3f), at(1.0f, 1.0f)};
				break;
			default:
				points = {at(0.0f, 0.3f), at(0.64f, 0.3f), at(0.82f, 1.0f)};
				break;
			}
			painter.Lines(points, 1.4f, paint);
		}
	}

	EQBody::EQBody(Studio& studio, ElementHandle parent, DeviceID device) : CardBody(studio, device) {
		const ElementHandle all = mKit.Box(parent, "row-top fill");
		const ElementHandle knobs = mKit.Box(all, "eq-knobs");
		const char* names[3] = {"Freq", "Gain", "Q"};
		for (usize i = 0; i < mKnobs.size(); ++i) {
			mKnobs[i] = std::make_unique<Knob>(studio, knobs, std::make_unique<ParamSource>(studio, GetParam(eqeight::BandParam(0, 0, (eqeight::BandField)i))));
			mKnobs[i]->SetLabel(names[i]);
		}
		const ElementHandle middle = mKit.Box(all, "column fill");
		mGraph = std::make_unique<Graph>(*this, middle);
		mStrip = std::make_unique<Strip>(*this, middle);

		const ElementHandle side = mKit.Box(all, "card-side-column");
		const ElementHandle icons = mKit.Box(side, "row side-row");
		mListen = IconButton(mKit, icons, Icon::Headphones, "Hear only the selected band", [this] { mListening = !mListening; });
		mAnalyzer = IconButton(mKit, icons, Icon::Bars, "Show the spectrum", [this] { SetSetting("analyzer", GetSetting("analyzer", 1.0) > 0.5 ? 0.0 : 1.0); });
		const auto control = [&](ParamKey key, const char* tooltip) -> ValueControl& {
			ValueControl& made = AddControl(mKit.Box(side, "side-row column"), key);
			GetContext().SetTooltip(made.GetElement(), tooltip);
			return made;
		};
		control(eqeight::Mode, "Stereo: 1 curve for both channels\nL/R: 1 curve per channel\nM/S: 1 curve for mid, 1 for side");
		const ElementHandle sets = mKit.Box(side, "row side-row");
		for (u32 set = 0; set < eqeight::kSets; ++set)
			mSets[set] = mKit.Button(sets, "", [this, set] { SetSetting("set", set); }, "button half-button");
		GetContext().SetTooltip(sets, "Curve to edit");
		control(eqeight::AdaptQ, "Narrower bells at higher gain (like analog EQs)");
		const auto box = [&](ParamKey key, const char* caption, const char* tooltip) {
			const ElementHandle row = mKit.Box(side, "side-row column");
			std::unique_ptr<ValueBox> made = std::make_unique<ValueBox>(mStudio, row, std::make_unique<ParamSource>(mStudio, GetParam(key)));
			made->SetCaption(caption);
			GetContext().SetTooltip(made->GetElement(), tooltip);
			Keep(std::move(made));
		};
		box(eqeight::Scale, "Scale", "Scale gain of all shelves/bells");
		box(eqeight::OutputGain, "Gain", "Output gain");
		control(eqeight::Oversample, "2x oversampling (correct shapes at high frequencies).\nAdds latency");
	}

	EQBody::~EQBody() {
		if (const std::shared_ptr<EQMonitor> monitor = mMonitor.lock())
			monitor->audition.store(-1, std::memory_order_relaxed);
	}

	std::string EQBody::GetLabel() const {
		return std::format("EQ Eight: Band {}", mBand + 1);
	}

	void EQBody::Select(u32 band) {
		mBand = band;
		SetSetting("band", band);
	}

	void EQBody::Toggle(u32 band) {
		Select(band);
		mSession.GetControls().Set(GetBand(eqeight::On), Get(mSet, band, eqeight::On) > 0.5 ? 0.0 : 1.0);
	}

	void EQBody::Update(const Device& device) {
		mValues = GetLiveValues(device);
		const u32 mode = (u32)std::lround(mValues[eqeight::Mode]);
		mBand = (u32)std::clamp(GetSetting("band", 0.0), 0.0, eqeight::kBands - 1.0);
		mSet = mode == eqeight::Stereo ? 0 : (u32)std::clamp(GetSetting("set", 0.0), 0.0, 1.0);

		const u32 shown = mSet * eqeight::kBands + mBand;
		if (shown != mShownKnobs) {
			mShownKnobs = shown;
			for (usize i = 0; i < mKnobs.size(); ++i)
				mKnobs[i]->SetSource(std::make_unique<ParamSource>(mStudio, GetBand((eqeight::BandField)i)));
		}
		for (u32 set = 0; set < eqeight::kSets; ++set) {
			mKit.SetText(mSets[set], kSetNames[mode][set]);
			mKit.SetClass(mSets[set], "button-on", set == mSet && mode != eqeight::Stereo);
			mKit.SetClass(mSets[set], "button-off", mode == eqeight::Stereo);
		}

		const bool analyzes = GetSetting("analyzer", 1.0) > 0.5;
		mListen.SetOn(mListening);
		mAnalyzer.SetOn(analyzes);
		const f64 passed = std::clamp(mStudio.GetSeconds() - mSeconds, 0.0, 0.1);
		mSeconds = mStudio.GetSeconds();
		if (const std::shared_ptr<EQMonitor> monitor = Watch<EQMonitor>()) {
			mMonitor = monitor;
			monitor->audition.store(mListening ? (i32)shown : -1, std::memory_order_relaxed);
			if (analyzes)
				mReadout.Refresh(*monitor, mEngine.GetSampleRate(), passed);
		}
	}

	void EQBody::OpenTypes(u32 band, Vec2 anchor, bool withSwitch) {
		Select(band);
		const DeviceType& type = *FindDeviceType("EQEight");
		const std::vector<std::string>& names = type.params[eqeight::BandParam(0, 0, eqeight::Type)].choices;
		std::vector<ui::Widgets::MenuItem> items;
		for (usize i = 0; i < names.size(); ++i) {
			ui::Widgets::MenuItem item;
			item.label = names[i];
			item.checked = i == (usize)std::lround(Get(mSet, band, eqeight::Type));
			item.onSelect = [this, i] { mSession.GetControls().Set(GetBand(eqeight::Type), (f64)i); };
			items.push_back(std::move(item));
		}
		if (withSwitch) {
			ui::Widgets::MenuItem on;
			on.label = "On";
			on.separatorBefore = true;
			on.checked = Get(mSet, band, eqeight::On) > 0.5;
			on.onSelect = [this, band] { Toggle(band); };
			items.push_back(std::move(on));
			ui::Widgets::MenuItem flat;
			flat.label = "Reset Gain and Q";
			flat.onSelect = [this] { mSession.GetControls().Set(GetLabel(), {{GetBand(eqeight::Gain), 0.0}, {GetBand(eqeight::Q), 0.71}}); };
			items.push_back(std::move(flat));
		}
		mStudio.OpenMenu(mLife, anchor, std::move(items));
	}

	f32 EQBody::Graph::ToY(f64 db) const {
		const f32 half = GetHeight() / 2.0f;
		return half - (f32)std::clamp(db / mBody.GetRange(), -1.2, 1.2) * half;
	}

	Vec2 EQBody::Graph::GetHandle(u32 band) const {
		const f64 frequency = mBody.Get(mBody.mSet, band, eqeight::Frequency);
		const u32 type = (u32)std::lround(mBody.Get(mBody.mSet, band, eqeight::Type));
		f64 db = 0.0;
		if (eqeight::UsesGain(type)) {
			db = mBody.Get(mBody.mSet, band, eqeight::Gain) * mBody.mValues[eqeight::Scale] / 100.0;
		} else if (type != eqeight::Notch) {
			std::vector<f64> values = mBody.mValues;
			values[eqeight::BandParam(mBody.mSet, band, eqeight::On)] = 1.0;
			f32 own = 0.0f;
			eqeight::GetResponseDb(values, mBody.mSet, band, mBody.mEngine.GetSampleRate(), {&frequency, 1}, {&own, 1});
			db = own;
		}
		return Vec2((f32)GetAxis().ToPosition(frequency), std::clamp(ToY(db), kHandle, std::max(GetHeight() - kHandle, kHandle)));
	}

	std::optional<u32> EQBody::Graph::FindHandle(Vec2 at) const {
		std::optional<u32> nearest;
		f32 best = kReach;
		for (u32 band = 0; band < eqeight::kBands; ++band) {
			const Vec2 handle = GetHandle(band);
			const f32 distance = std::hypot(at.x - handle.x, at.y - handle.y) - (band == mBody.mBand ? 2.0f : 0.0f);
			if (distance < best) {
				best = distance;
				nearest = band;
			}
		}
		return nearest;
	}

	void EQBody::Graph::DrawSpectrum(Painter& painter) {
		const std::vector<f32>& spectrum = mBody.mReadout.GetSpectrum();
		const f32 width = painter.GetWidth();
		const f32 height = painter.GetHeight();
		std::vector<Vec2> line;
		const f32 step = width / (f32)(spectrum.size() - 1);
		for (usize i = 0; i < spectrum.size(); ++i) {
			const f32 level = std::clamp((spectrum[i] + kSpectrumDb) / kSpectrumDb, 0.0f, 1.0f);
			const f32 y = height - level * height;
			line.push_back(Vec2((f32)i * step, y));
			if (level > 0.0f)
				painter.Column(((f32)i - 0.5f) * step, step, y, height, theme::kSpectrumFill);
		}
		painter.Lines(line, 1.0f, theme::kSpectrumEdge);
	}

	void EQBody::Graph::DrawCurve(Painter& painter, u32 set, u32 band, Paint paint, f32 width, bool filled) {
		const LogAxis axis = GetAxis();
		const usize count = (usize)std::max(GetWidth() / 2.0f, 2.0f) + 1;
		std::vector<f64> frequencies(count);
		std::vector<f32> response(count);
		for (usize i = 0; i < count; ++i)
			frequencies[i] = axis.ToValue(axis.length * (f64)i / (f64)(count - 1));
		eqeight::GetResponseDb(mBody.mValues, set, band, mBody.mEngine.GetSampleRate(), frequencies, response);
		std::vector<Vec2> points(count);
		const f32 zero = ToY(0.0);
		const f32 step = GetWidth() / (f32)(count - 1);
		for (usize i = 0; i < count; ++i) {
			points[i] = Vec2((f32)i * step, ToY(response[i]));
			if (filled && std::abs(points[i].y - zero) > 0.5f)
				painter.Column(points[i].x - step / 2.0f, step, std::min(points[i].y, zero), std::max(points[i].y, zero), WithAlpha(paint, 0.16f));
		}
		painter.Lines(points, width, paint);
	}

	void EQBody::Graph::Draw(Painter& painter) {
		if (mBody.mValues.empty())
			return;
		const ui::Rect area = painter.GetArea();
		painter.Fill(area, theme::kGraphGround, theme::kRadius);
		painter.PushClip(area);
		DrawFrequencyGrid(painter, GetAxis(), 0.0f, area.h);
		const f64 range = mBody.GetRange();
		const f64 step = range > 20.0 ? 12.0 : range > 10.0 ? 6.0 : 3.0;
		for (f64 db = -std::floor(range / step) * step; db <= range; db += step) {
			const f32 y = ToY(db);
			painter.Horizontal(y, 0.0f, area.w, std::abs(db) < 0.1 ? theme::kGridBar : theme::kGridBeat);
			if (std::abs(db) < range - 0.1)
				painter.Text({4.0f, y - 7.0f, 30.0f, 14.0f}, std::format("{:g}", db), {.size = theme::kFontCaption, .paint = theme::kTextDim});
		}
		if (mBody.GetSetting("analyzer", 1.0) > 0.5)
			DrawSpectrum(painter);

		if (std::lround(mBody.mValues[eqeight::Mode]) != eqeight::Stereo)
			DrawCurve(painter, 1 - mBody.mSet, eqeight::kAllBands, WithAlpha(theme::kGraphCool, 0.35f), 1.0f, false);
		if (mHeld)
			DrawCurve(painter, mBody.mSet, *mHeld, WithAlpha(theme::kAccent, 0.5f), 1.0f, false);
		DrawCurve(painter, mBody.mSet, eqeight::kAllBands, theme::kGraphCurve, 2.0f, true);

		const std::optional<u32> under = mHeld ? mHeld : IsHovered() ? FindHandle(GetMouse()) : std::nullopt;
		for (u32 i = 0; i < eqeight::kBands; ++i) {
			const u32 band = (mBody.mBand + 1 + i) % eqeight::kBands;
			const Vec2 handle = GetHandle(band);
			const bool on = mBody.Get(mBody.mSet, band, eqeight::On) > 0.5;
			const bool chosen = band == mBody.mBand;
			painter.Disc(handle.x, handle.y, kHandle, on ? (chosen || under == band ? theme::kAccentHover : theme::kAccentPressed) : theme::kButton);
			if (chosen)
				painter.Ring(handle.x, handle.y, kHandle + 1.0f, 1.5f, theme::kText);
			painter.Text({handle.x - kHandle, handle.y - kHandle, kHandle * 2.0f, kHandle * 2.0f}, std::format("{}", band + 1), {.size = theme::kFontCaption, .paint = on ? theme::kTextDark : theme::kTextMuted, .weight = 600}, Align::Center);
		}
		painter.PopClip();
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);

		if (under && (mHeld || IsHovered())) {
			const DeviceType& type = *FindDeviceType("EQEight");
			const auto text = [&](eqeight::BandField field) {
				const ParamSpec& spec = type.params[eqeight::BandParam(mBody.mSet, *under, field)];
				return params::Format(spec, mBody.Get(mBody.mSet, *under, field));
			};
			if (mHeld) {
				const Vec2 handle = GetHandle(*under);
				const std::string plate = std::format("{}  {}  Q {}", text(eqeight::Frequency), text(eqeight::Gain), text(eqeight::Q));
				const TextLook look = {.size = theme::kFontCaption, .paint = theme::kText};
				const f32 width = painter.Measure(plate, look).x + 12.0f;
				const f32 x = std::clamp(handle.x - width / 2.0f, 2.0f, std::max(area.w - width - 2.0f, 2.0f));
				const f32 y = handle.y > 40.0f ? handle.y - 32.0f : handle.y + 14.0f;
				painter.Fill({x, y, width, 18.0f}, theme::kOverlay, theme::kRadius);
				painter.Text({x, y, width, 18.0f}, plate, look, Align::Center);
			} else {
				SetHint(std::format("{}: {}\n{}, {}, Q {}\nDrag to move (Alt: Q, Shift: slow). Wheel to change Q, double-click to turn on/off", *under + 1, text(eqeight::Type), text(eqeight::Frequency), text(eqeight::Gain), text(eqeight::Q)));
			}
		}
	}

	void EQBody::Graph::OnPress(Vec2 at) {
		mBody.mWorkspace.area = Area::Devices;
		mHeld = FindHandle(at);
		mMoved = false;
		if (!mHeld)
			return;
		mBody.Select(*mHeld);
		mLast = at;
		mFrequency = mBody.Get(mBody.mSet, *mHeld, eqeight::Frequency);
		mGain = mBody.Get(mBody.mSet, *mHeld, eqeight::Gain);
		mQ = mBody.Get(mBody.mSet, *mHeld, eqeight::Q);
	}

	void EQBody::Graph::OnDrag(Vec2 at) {
		if (!mHeld || (!mMoved && std::hypot(at.x - mLast.x, at.y - mLast.y) < 2.0f))
			return;
		mMoved = true;
		const f64 speed = HasFlag(GetMods(), KeyMod::Shift) ? 0.2 : 1.0;
		const f64 x = (at.x - mLast.x) * speed;
		const f64 y = (at.y - mLast.y) * speed;
		mLast = at;
		if (HasFlag(GetMods(), KeyMod::Alt)) {
			mQ = std::clamp(mQ * std::pow(10.0, -y / (GetHeight() / 2.0)), 0.1, 18.0);
		} else {
			mFrequency *= std::pow(eqeight::kMaxFrequency / eqeight::kMinFrequency, x / std::max(GetWidth(), 1.0f));
			const f64 scale = std::max(mBody.mValues[eqeight::Scale] / 100.0, 0.1);
			if (eqeight::UsesGain((u32)std::lround(mBody.Get(mBody.mSet, *mHeld, eqeight::Type))))
				mGain -= y * mBody.GetRange() / (GetHeight() / 2.0) / scale;
		}
		const ParamKey first = eqeight::BandParam(mBody.mSet, *mHeld, eqeight::Frequency);
		const auto turn = [&](eqeight::BandField field, f64 value) {
			const ParamSpec& spec = FindDeviceType("EQEight")->params[first + field];
			return Controls::Turn{mBody.GetParam(first + field), params::Clamp(spec, value)};
		};
		mBody.mSession.GetControls().Drag(this, mBody.GetLabel(), {turn(eqeight::Frequency, mFrequency), turn(eqeight::Gain, mGain), turn(eqeight::Q, mQ)});
	}

	void EQBody::Graph::OnRelease() {
		mHeld.reset();
		if (mBody.mDocument.GetDragOwner() == this)
			mBody.mDocument.EndDrag();
	}

	void EQBody::Graph::OnDoubleClick(Vec2 at) {
		if (const std::optional<u32> band = FindHandle(at)) {
			mBody.Toggle(*band);
			return;
		}
		for (u32 band = 0; band < eqeight::kBands; ++band) {
			if (mBody.Get(mBody.mSet, band, eqeight::On) > 0.5)
				continue;
			mBody.Select(band);
			const f64 gain = (0.5 - at.y / GetHeight()) * 2.0 * mBody.GetRange();
			mBody.mSession.GetControls().Set(mBody.GetLabel(), {{mBody.GetBand(eqeight::Frequency), std::clamp(GetAxis().ToValue(at.x), eqeight::kMinFrequency, eqeight::kMaxFrequency)}, {mBody.GetBand(eqeight::Gain), std::clamp(gain, -eqeight::kMaxGainDb, eqeight::kMaxGainDb)}, {mBody.GetBand(eqeight::Type), (f64)eqeight::Bell}, {mBody.GetBand(eqeight::On), 1.0}});
			return;
		}
	}

	bool EQBody::Graph::OnWheel(Vec2 notches, Vec2 at) {
		const std::optional<u32> band = FindHandle(at);
		if (!band || notches.y == 0.0f)
			return false;
		mBody.Select(*band);
		const f64 factor = HasFlag(GetMods(), KeyMod::Shift) ? 1.02 : 1.15;
		mBody.mSession.GetControls().Set(mBody.GetBand(eqeight::Q), std::clamp(mBody.Get(mBody.mSet, *band, eqeight::Q) * std::pow(factor, notches.y), 0.1, 18.0), true);
		return true;
	}

	void EQBody::Graph::OnRightClick(Vec2 at) {
		if (const std::optional<u32> band = FindHandle(at)) {
			mBody.OpenTypes(*band, mBody.GetContext().GetPointerPosition(), true);
			return;
		}
		std::vector<ui::Widgets::MenuItem> items;
		for (const f64 range : {6.0, 15.0, 30.0}) {
			ui::Widgets::MenuItem item;
			item.label = std::format("Show {:g} dB", range);
			item.checked = mBody.GetRange() == range;
			item.onSelect = [this, range] { mBody.SetSetting("range", range); };
			items.push_back(std::move(item));
		}
		mBody.mStudio.OpenMenu(mBody.mLife, std::move(items));
	}

	void EQBody::Strip::Draw(Painter& painter) {
		if (mBody.mValues.empty())
			return;
		const f32 slot = (painter.GetWidth() + kSlotGap) / (f32)eqeight::kBands;
		const Vec2 mouse = GetMouse();
		for (u32 band = 0; band < eqeight::kBands; ++band) {
			const f32 x = slot * (f32)band;
			const f32 width = slot - kSlotGap;
			const bool on = mBody.Get(mBody.mSet, band, eqeight::On) > 0.5;
			const bool chosen = band == mBody.mBand;
			const bool over = IsHovered() && mouse.x >= x && mouse.x < x + width;
			painter.Fill({x, 0.0f, width, kSlotTop}, over && mouse.y < kSlotTop ? theme::kHover : theme::kRaised, theme::kRadius);
			painter.Frame({x, 0.0f, width, kSlotTop}, chosen ? theme::kAccent : theme::kBorder, 1.0f, theme::kRadius);
			DrawShape(painter, (u32)std::lround(mBody.Get(mBody.mSet, band, eqeight::Type)), {x + 6.0f, 4.0f, width - 24.0f, kSlotTop - 8.0f}, on ? theme::kText : theme::kTextDim);
			painter.Icon(Icon::CaretDown, x + width - 9.0f, kSlotTop / 2.0f, 9.0f, theme::kTextMuted);

			const ui::Rect box(x, kSlotTop + 4.0f, 13.0f, 13.0f);
			painter.Fill(box, on ? theme::kAccent : theme::kWell, theme::kRadius);
			painter.Frame(box, theme::kBorder, 1.0f, theme::kRadius);
			painter.Text({x + 18.0f, box.y - 1.0f, width - 18.0f, 15.0f}, std::format("{}", band + 1), {.size = theme::kFontCaption, .paint = chosen ? theme::kAccent : theme::kTextMuted, .weight = 600});
			if (over)
				SetHint(mouse.y < kSlotTop ? "Filter type" : mouse.x < x + 15.0f ? (on ? "Turn band off" : "Turn band on") : "Select band");
		}
	}

	void EQBody::Strip::OnPress(Vec2 at) {
		mBody.mWorkspace.area = Area::Devices;
		const f32 slot = (GetWidth() + kSlotGap) / (f32)eqeight::kBands;
		const u32 band = std::min((u32)std::max(at.x / slot, 0.0f), eqeight::kBands - 1);
		const f32 x = at.x - slot * (f32)band;
		if (at.y < kSlotTop) {
			const Vec2 under = mBody.mKit.GetUnder(GetElement());
			const f32 scale = mBody.mKit.GetScale();
			mBody.OpenTypes(band, Vec2(under.x + slot * (f32)band * scale, under.y - (GetHeight() - kSlotTop) * scale), false);
		} else if (x < 15.0f) {
			mBody.Toggle(band);
		} else {
			mBody.Select(band);
		}
	}
}
