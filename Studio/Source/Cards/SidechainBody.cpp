#include "Cards/SidechainBody.h"

#include "Devices/DeviceTypes.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kDetectorTop = -6.0f;
		constexpr f32 kDetectorBottom = -60.0f;
		constexpr f32 kReduction = 30.0f;
		constexpr f32 kReach = 10.0f;
	}

	SidechainBody::SidechainBody(Studio& studio, ElementHandle parent, DeviceID device) : CardBody(studio, device) {
		const ElementHandle head = mKit.Box(parent, "card-tools");
		mSource = std::make_unique<SourceBox>(studio, head, device, "value-box fill");
		std::unique_ptr<ChoiceBox> mode = std::make_unique<ChoiceBox>(studio, head, std::make_unique<ParamSource>(studio, GetParam(autosidechain::Mode)), "value-box sidechain-mode");
		GetContext().SetTooltip(mode->GetElement(), "Follow: duck by the level of the source (like a compressor)\nDuck: hits of the source start the envelope below\nFree: repeat the envelope on the beat (no source)");
		Keep(std::move(mode));
		mListen = IconButton(mKit, head, Icon::Headphones, "Hear the filtered source", [this] { mListening = !mListening; });

		const ElementHandle box = mKit.Box(parent, "graph-box");
		mGraph = std::make_unique<Graph>(*this, box);
		mView = mKit.Button(box, "", [this] { SetSetting("scope", ShowsScope() ? 0.0 : 1.0); }, "button small-button graph-corner");
		const ElementHandle below = mKit.Box(parent, "sidechain-knobs");
		mKnobRow = mKit.Box(below, "row fill");
		mPage = IconButton(mKit, below, Icon::More, "More controls", [this] { mMore = !mMore; });
	}

	SidechainBody::~SidechainBody() {
		if (mMonitor)
			mMonitor->listen.store(false, std::memory_order_relaxed);
	}

	void SidechainBody::ShowKnobs() {
		using namespace autosidechain;
		const u32 mode = GetMode();
		if (mShown == std::pair(mode, mMore))
			return;
		mShown = std::pair(mode, mMore);
		std::vector<ParamKey> keys;
		if (mode == Follow)
			keys = mMore ? std::vector<ParamKey>{Knee, HighPass, LowPass} : std::vector<ParamKey>{Threshold, Ratio, Attack, Hold, Release, Amount};
		else if (mode == Duck)
			keys = mMore ? std::vector<ParamKey>{Hold, HighPass, LowPass} : std::vector<ParamKey>{Threshold, Depth, Attack, Release, autosidechain::Curve, Amount};
		else
			keys = mMore ? std::vector<ParamKey>{Hold} : std::vector<ParamKey>{Rate, Depth, Attack, Release, autosidechain::Curve, Amount};
		mKnobs.clear();
		for (const ParamKey key : keys) {
			std::unique_ptr<ParamSource> source = std::make_unique<ParamSource>(mStudio, GetParam(key));
			if (key == Rate)
				mKnobs.push_back(std::make_unique<ChoiceBox>(mStudio, mKnobRow, std::move(source), "value-box sidechain-rate"));
			else
				mKnobs.push_back(std::make_unique<Knob>(mStudio, mKnobRow, std::move(source)));
		}
	}

	void SidechainBody::Update(const Device& device) {
		mValues = GetLiveValues(device);
		ShowKnobs();
		const u32 mode = GetMode();
		mListen.SetOn(mListening);
		mPage.SetOn(mMore);
		mKit.SetShown(mView, mode != autosidechain::Follow);
		mKit.SetText(mView, ShowsScope() ? "Shape" : "Scope");
		mKit.SetShown(mSource->GetElement(), true);
		if (std::shared_ptr<SidechainMonitor> monitor = Watch<SidechainMonitor>()) {
			mMonitor = std::move(monitor);
			mMonitor->listen.store(mListening, std::memory_order_relaxed);
		}
	}

	f64 SidechainBody::Graph::GetSpan() const {
		if (mHeld)
			return mHeldSpan;
		if (mBody.GetMode() == autosidechain::Free) {
			const f64 bpm = mBody.mSession.GetControls().GetLive({mBody.mDocument.Get().master->id, (ParamKey)MixerParam::BPM, {}});
			const usize rate = std::min((usize)std::lround(mBody.mValues[autosidechain::Rate]), autosidechain::kRateBeats.size() - 1);
			return std::max(autosidechain::kRateBeats[rate] * 60.0 / std::max(bpm, 1.0), 0.01);
		}
		return std::max(autosidechain::GetEnvelopeSeconds(mBody.mValues) * 1.02, 0.01);
	}

	std::vector<SidechainBody::Graph::Handle> SidechainBody::Graph::GetHandles() const {
		using namespace autosidechain;
		const std::vector<f64>& values = mBody.mValues;
		const f64 depth = values[Depth];
		const f64 attack = values[Attack] / 1000.0;
		const f64 hold = values[Hold] / 1000.0;
		const f64 release = values[Release] / 1000.0;
		const f64 middle = attack + hold + release * 0.5;
		return {
			{Attack, false, Vec2(ToX(attack), ToY(depth))},
			{Hold, false, Vec2(ToX(attack + hold), ToY(depth))},
			{Release, false, Vec2(ToX(attack + hold + release), ToY(0.0))},
			{Depth, true, Vec2(ToX(attack + hold * 0.5), ToY(depth))},
			{autosidechain::Curve, true, Vec2(ToX(middle), ToY(depth * GetEnvelope(values, middle)))}};
	}

	std::optional<SidechainBody::Graph::Handle> SidechainBody::Graph::FindHandle(Vec2 at) const {
		std::optional<Handle> nearest;
		f32 best = kReach;
		for (const Handle& handle : GetHandles()) {
			const f32 distance = std::hypot(at.x - handle.at.x, at.y - handle.at.y);
			if (distance < best) {
				best = distance;
				nearest = handle;
			}
		}
		return nearest;
	}

	void SidechainBody::Graph::DrawScope(Painter& painter) {
		const f32 width = painter.GetWidth();
		const f32 height = painter.GetHeight();
		for (f32 db = 6.0f; db < kReduction; db += 6.0f)
			painter.Horizontal(db / kReduction * height, 0.0f, width, theme::kGridSub);
		const auto toLevel = [&](f64 db) { return height - (f32)std::clamp((db - kDetectorBottom) / (kDetectorTop - kDetectorBottom), 0.0, 1.0) * height; };
		if (mBody.mMonitor) {
			const SidechainMonitor& monitor = *mBody.mMonitor;
			const u32 write = monitor.write.load(std::memory_order_relaxed);
			const f32 step = width / (f32)(SidechainMonitor::kPoints - 1);
			std::vector<Vec2> level(SidechainMonitor::kPoints);
			std::vector<Vec2> reduction(SidechainMonitor::kPoints);
			for (u32 i = 0; i < SidechainMonitor::kPoints; ++i) {
				const SidechainMonitor::Point& point = monitor.points[(write + i) % SidechainMonitor::kPoints];
				const f32 x = (f32)i * step;
				level[i] = Vec2(x, toLevel(point.detectorDb.load(std::memory_order_relaxed)));
				reduction[i] = Vec2(x, std::clamp(-point.reductionDb.load(std::memory_order_relaxed) / kReduction, 0.0f, 1.0f) * height);
				if (reduction[i].y > 0.5f)
					painter.Column(x - step / 2.0f, step, 0.0f, reduction[i].y, WithAlpha(theme::kAccent, 0.18f));
			}
			painter.Lines(level, 1.0f, WithAlpha(theme::kGraphCool, 0.5f));
			painter.Lines(reduction, 1.5f, theme::kAccent);
		}
		if (mBody.GetMode() != autosidechain::Free)
			painter.Dashes(toLevel(mBody.mValues[autosidechain::Threshold]), 0.0f, width, 4.0f, 4.0f, 1.0f, WithAlpha(theme::kGraphCool, 0.75f));
	}

	void SidechainBody::Graph::DrawShape(Painter& painter) {
		const f32 width = painter.GetWidth();
		const f32 height = painter.GetHeight();
		const std::vector<f64>& values = mBody.mValues;
		const f64 depth = values[autosidechain::Depth];
		const f64 span = GetSpan();
		const f32 start = mBody.GetMode() == autosidechain::Free ? autosidechain::GetCycleStart(values, span) : 0.0f;
		for (f64 db = 6.0; db < GetDbSpan(); db += 6.0)
			painter.Horizontal(ToY(-db), 0.0f, width, theme::kGridSub);
		const f64 bpm = mBody.mSession.GetControls().GetLive({mBody.mDocument.Get().master->id, (ParamKey)MixerParam::BPM, {}});
		for (f64 beat = 60.0 / std::max(bpm, 1.0); beat < span; beat += 60.0 / std::max(bpm, 1.0))
			painter.Vertical(ToX(beat), 0.0f, height, theme::kGridBar);

		const usize count = (usize)std::max(width / 2.0f, 2.0f) + 1;
		std::vector<Vec2> points(count);
		const f32 step = width / (f32)(count - 1);
		for (usize i = 0; i < count; ++i) {
			points[i] = Vec2((f32)i * step, ToY(depth * autosidechain::GetEnvelope(values, span * (f64)i / (f64)(count - 1), start)));
			painter.Column(points[i].x - step / 2.0f, step, 0.0f, points[i].y, WithAlpha(theme::kAccent, 0.18f));
		}
		painter.Lines(points, 2.0f, theme::kAccent);

		if (const f32 phase = mBody.mMonitor ? mBody.mMonitor->phase.load(std::memory_order_relaxed) : -1.0f; phase >= 0.0f) {
			const f64 seconds = phase * (mBody.GetMode() == autosidechain::Free ? span : autosidechain::GetEnvelopeSeconds(values));
			painter.Vertical(ToX(seconds), 0.0f, height, WithAlpha(theme::kPlayhead, 0.75f));
			painter.Disc(ToX(seconds), ToY(depth * autosidechain::GetEnvelope(values, seconds, start)), 3.0f, theme::kPlayhead);
		}
		const std::optional<Handle> under = mHeld ? mHeld : IsHovered() ? FindHandle(GetMouse()) : std::nullopt;
		for (const Handle& handle : GetHandles()) {
			const bool lit = under && under->key == handle.key;
			painter.Disc(handle.at.x, handle.at.y, 5.5f, theme::kGraphGround);
			painter.Disc(handle.at.x, handle.at.y, 4.5f, lit ? theme::kAccentHover : theme::kAccent);
		}
		SetCursor(!under ? SystemCursor::Arrow : under->vertical ? SystemCursor::ResizeNS : SystemCursor::ResizeEW);
		if (under) {
			const ParamSpec& spec = FindDeviceType("AutoSidechain")->params[under->key];
			const std::string text = std::format("{} {}", spec.GetLabel(), params::Format(spec, values[under->key]));
			const TextLook look = {.size = theme::kFontCaption, .paint = theme::kText};
			const f32 plate = painter.Measure(text, look).x + 12.0f;
			painter.Fill({width - plate - 4.0f, height - 22.0f, plate, 18.0f}, theme::kOverlay, theme::kRadius);
			painter.Text({width - plate - 4.0f, height - 22.0f, plate, 18.0f}, text, look, Align::Center);
		}
	}

	void SidechainBody::Graph::Draw(Painter& painter) {
		if (mBody.mValues.empty())
			return;
		const ui::Rect area = painter.GetArea();
		painter.Fill(area, theme::kGraphGround, theme::kRadius);
		painter.PushClip(area);
		const TextLook small = {.size = theme::kFontCaption, .paint = theme::kTextMuted};
		if (mBody.ShowsScope()) {
			SetCursor(SystemCursor::Arrow);
			DrawScope(painter);
		} else {
			DrawShape(painter);
		}
		const f32 reduction = mBody.mMonitor ? mBody.mMonitor->reductionDb.load(std::memory_order_relaxed) : 0.0f;
		painter.Text({7.0f, 4.0f, 120.0f, 14.0f}, std::format("{:.1f} dB", reduction), small);
		const DevicePlace place = find::DeviceByID(mBody.mDocument.Get(), mBody.GetDevice());
		if (place && mBody.GetMode() != autosidechain::Free && !find::TrackByID(mBody.mDocument.Get(), place.device->GetSidechain()->source))
			painter.Text({7.0f, area.h - 19.0f, area.w - 14.0f, 14.0f}, "Choose a source track", {.size = theme::kFontCaption, .paint = theme::kTextDim});
		painter.PopClip();
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
	}

	void SidechainBody::Graph::OnPress(Vec2 at) {
		mBody.mWorkspace.area = Area::Devices;
		if (mBody.ShowsScope())
			return;
		const f64 span = GetSpan();
		mHeld = FindHandle(at);
		if (!mHeld)
			return;
		mHeldSpan = span;
		mLast = at;
		mValue = mBody.mValues[mHeld->key];
	}

	void SidechainBody::Graph::OnDrag(Vec2 at) {
		if (!mHeld)
			return;
		const ParamSpec& spec = FindDeviceType("AutoSidechain")->params[mHeld->key];
		const f64 speed = HasFlag(GetMods(), KeyMod::Shift) ? 0.2 : 1.0;
		if (mHeld->vertical)
			mValue += (at.y - mLast.y) * speed * (mHeld->key == autosidechain::Depth ? -GetDbSpan() / GetHeight() : -0.012);
		else
			mValue += (at.x - mLast.x) * speed * GetSpan() * 1000.0 / GetWidth();
		mLast = at;
		mBody.mSession.GetControls().Drag(this, mBody.GetParam(mHeld->key), params::Clamp(spec, mValue));
	}

	void SidechainBody::Graph::OnRelease() {
		mHeld.reset();
		if (mBody.mDocument.GetDragOwner() == this)
			mBody.mDocument.EndDrag();
	}

	void SidechainBody::Graph::OnDoubleClick(Vec2 at) {
		if (const std::optional<Handle> handle = mBody.ShowsScope() ? std::nullopt : FindHandle(at))
			mBody.mSession.GetControls().Reset(mBody.GetParam(handle->key));
	}
}
