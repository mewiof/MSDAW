#include "Cards/AnalyzerBody.h"

#include "Cards/FrequencyGrid.h"
#include "DSP/Loudness.h"
#include "DSP/Math.h"
#include "Model/Pitch.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr usize kTraceFrames = 2048;
		constexpr const char* kViewNames[] = {"Spectrum", "Sonogram", "Stereo", "Loudness", "Scope"};

		Paint GetMeterPaint(f32 fill) {
			return fill > 0.95f ? theme::kMeterHigh : fill > 0.8f ? theme::kMeterMiddle : theme::kMeterLow;
		}

		Paint GetCorrelationPaint(f32 correlation) {
			return correlation < 0.0f ? theme::kDanger : correlation < 0.5f ? theme::kMeterMiddle : theme::kMeterLow;
		}

		std::string FormatHertz(f64 hertz) {
			return hertz >= 1000.0 ? std::format("{:.2f} kHz", hertz / 1000.0) : std::format("{:.1f} Hz", hertz);
		}
	}

	std::unique_ptr<ChoiceBox> AnalyzerBody::MakeChoice(ElementHandle parent, const char* setting, f64 fallback, std::vector<std::pair<std::string, f64>> choices, const char* tooltip) {
		ParamSpec spec;
		spec.label = setting;
		spec.unit = ParamUnit::Choice;
		spec.maximum = (f64)choices.size() - 1.0;
		std::vector<f64> values;
		for (const auto& [name, value] : choices) {
			spec.choices.push_back(name);
			values.push_back(value);
		}
		const auto get = [this, setting, fallback, values] {
			const f64 value = GetSetting(setting, fallback);
			usize nearest = 0;
			for (usize i = 0; i < values.size(); ++i) {
				if (std::abs(values[i] - value) < std::abs(values[nearest] - value))
					nearest = i;
			}
			return (f64)nearest;
		};
		const auto set = [this, setting, values](f64 index, const void*) { SetSetting(setting, values[(usize)std::lround(index)]); };
		std::unique_ptr<ChoiceBox> made = std::make_unique<ChoiceBox>(mStudio, parent, std::make_unique<NumberSource>(std::move(spec), get, set), "value-box analyzer-choice");
		GetContext().SetTooltip(made->GetElement(), tooltip);
		return made;
	}

	AnalyzerBody::AnalyzerBody(Studio& studio, ElementHandle parent, DeviceID device) : CardBody(studio, device) {
		const ElementHandle tabs = mKit.Box(parent, "card-tools");
		for (usize i = 0; i < mTabs.size(); ++i)
			mTabs[i] = mKit.Button(tabs, kViewNames[i], [this, i] { SetSetting("view", (f64)i); }, "button half-button");
		mPicture = std::make_unique<Picture>(*this, parent);

		const ElementHandle below = mKit.Box(parent, "analyzer-tools");
		mChannels = MakeChoice(below, "channel", 0.0, {{"L / R", 0.0}, {"M / S", 1.0}, {"Mono", 2.0}}, "L/R, or M/S (mid = same in both channels, side = the rest).\nM/S shows if the low end is centered");
		mTilt = MakeChoice(below, "tilt", 4.5, {{"0 dB/oct", 0.0}, {"3 dB/oct", 3.0}, {"4.5 dB/oct", 4.5}, {"6 dB/oct", 6.0}}, "Tilts the curve around 1 kHz.\nBalanced mixes look flat at 3-4.5");
		mHold = mKit.Button(below, "Peaks", [this] { SetSetting("hold", GetSetting("hold", 1.0) > 0.5 ? 0.0 : 1.0); }, "button small-button");
		GetContext().SetTooltip(mHold, "Show peak levels");
		mFloor = MakeChoice(below, "floor", -96.0, {{"From -60 dB", -60.0}, {"From -72 dB", -72.0}, {"From -96 dB", -96.0}, {"From -120 dB", -120.0}}, "Lowest level shown (higher = only loud parts)");
		mTrigger = MakeChoice(below, "trigger", 1.0, {{"Free", 0.0}, {"Edge", 1.0}, {"Beat", 2.0}}, "Free: latest audio\nEdge: start at a rising edge (steady picture for tones)\nBeat: start on a beat (steady picture for loops)");
		ParamSpec window;
		window.label = "Window";
		window.minimum = 1.0;
		window.maximum = 200.0;
		window.initial = 20.0;
		window.unit = ParamUnit::Milliseconds;
		window.logarithmic = true;
		mWindow = std::make_unique<ValueBox>(studio, below, std::make_unique<NumberSource>(window, [this] { return GetSetting("window", 20.0); }, [this](f64 value, const void*) { SetSetting("window", value); }), "value-box analyzer-choice");
		GetContext().SetTooltip(mWindow->GetElement(), "Shown time");
		mNote = mKit.Label(below, "", "caption");
		mKit.Box(below, "fill");
		mFreeze = mKit.Button(below, "Freeze", [this] { mFrozen = !mFrozen; }, "button small-button");
		GetContext().SetTooltip(mFreeze, "Freeze the picture");
		const ElementHandle reset = mKit.Button(below, "Reset", [this] {
			if (mReadout)
				mReadout->Clear();
		}, "button small-button analyzer-last");
		GetContext().SetTooltip(reset, "Reset peaks/loudness/sonogram");
	}

	void AnalyzerBody::Capture(f64 passed) {
		const View view = GetView();
		const AnalyzerMonitor& monitor = mReadout->GetMonitor();
		if (view != View::Loudness && view != View::Scope)
			mReadout->RefreshSpectrum(view == View::Sonogram ? (u32)analyzer::Mono : GetChannels(), view == View::Stereo ? 0.0f : (f32)GetSetting("tilt", 4.5), passed);
		if (view == View::Stereo) {
			for (std::vector<f32>& side : mTrace)
				side.resize(kTraceFrames);
			monitor.tap.Read(mTrace[0].data(), mTrace[1].data(), kTraceFrames, monitor.tap.GetEnd());
			mLevels.correlation = monitor.correlation.load(std::memory_order_relaxed);
		} else if (view == View::Scope) {
			const f64 rate = monitor.sampleRate.load(std::memory_order_relaxed);
			const usize frames = std::clamp((usize)(GetSetting("window", 20.0) * 0.001 * rate), (usize)16, monitor.tap.GetCapacity() / 2);
			const u64 start = mReadout->FindScopeStart((u32)std::lround(GetSetting("trigger", 1.0)), frames);
			for (std::vector<f32>& side : mScope)
				side.resize(frames);
			monitor.tap.Read(mScope[0].data(), mScope[1].data(), frames, start + frames);
		} else if (view == View::Loudness) {
			mReadout->RefreshCrest();
			mLevels.momentary = mReadout->GetMomentary();
			mLevels.shortTerm = mReadout->GetShortTerm();
			mLevels.integrated = mReadout->GetIntegrated();
			mLevels.range = mReadout->GetRange();
			mLevels.crest = mReadout->GetCrestDb();
			mLevels.offset = 0.0f;
			for (usize side = 0; side < 2; ++side) {
				mLevels.peak[side] = std::max((f32)dsp::GainToDb(monitor.peak[side].load(std::memory_order_relaxed)), mLevels.peak[side] - (f32)passed * 30.0f);
				mLevels.held[side] = (f32)dsp::GainToDb(monitor.heldPeak[side].load(std::memory_order_relaxed));
				mLevels.level[side] = (f32)dsp::GainToDb(monitor.level[side].load(std::memory_order_relaxed));
				mLevels.offset = std::max(mLevels.offset, std::abs(monitor.offset[side].load(std::memory_order_relaxed)));
			}
		}
	}

	void AnalyzerBody::Update(const Device&) {
		const View view = GetView();
		mReadout = mSession.GetReadouts().Find(GetDevice());
		const f64 passed = std::clamp(mStudio.GetSeconds() - mSeconds, 0.0, 0.1);
		mSeconds = mStudio.GetSeconds();
		if (mReadout && !mFrozen)
			Capture(passed);

		for (usize i = 0; i < mTabs.size(); ++i)
			mKit.SetClass(mTabs[i], "button-on", i == (usize)view);
		mKit.SetShown(mChannels->GetElement(), view == View::Spectrum);
		mKit.SetShown(mTilt->GetElement(), view == View::Spectrum);
		mKit.SetShown(mHold, view == View::Spectrum);
		mKit.SetClass(mHold, "button-on", GetSetting("hold", 1.0) > 0.5);
		mKit.SetShown(mFloor->GetElement(), view == View::Sonogram);
		mKit.SetShown(mTrigger->GetElement(), view == View::Scope);
		mKit.SetShown(mWindow->GetElement(), view == View::Scope);
		mKit.SetText(mNote, view == View::Stereo ? "Vertical = same in mono, horizontal = lost in mono" : view == View::Loudness ? "Integrated/range measured since the last reset" : "");
		mKit.SetClass(mFreeze, "button-on", mFrozen);
	}

	f32 AnalyzerBody::Picture::ToLevel(f32 db) const {
		return std::clamp((db - mBody.GetFloor()) / std::max(mBody.GetCeiling() - mBody.GetFloor(), 1.0f), 0.0f, 1.0f);
	}

	void AnalyzerBody::Picture::Draw(Painter& painter) {
		const ui::Rect area = painter.GetArea();
		if (mBody.GetView() == View::Loudness) {
			if (mBody.mReadout)
				DrawLoudness(painter);
			return;
		}
		painter.Fill(area, theme::kGraphGround, theme::kRadius);
		painter.PushClip(area);
		if (mBody.mReadout) {
			switch (mBody.GetView()) {
			case View::Spectrum:
				DrawSpectrum(painter);
				break;
			case View::Sonogram:
				DrawSonogram(painter);
				break;
			case View::Stereo:
				DrawStereo(painter);
				break;
			default:
				DrawScope(painter);
				break;
			}
		}
		painter.PopClip();
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
	}

	void AnalyzerBody::Picture::DrawSpectrum(Painter& painter) {
		const f32 width = painter.GetWidth();
		const f32 height = painter.GetHeight();
		const LogAxis axis = {analyzer::kMinFrequency, analyzer::kMaxFrequency, 0.0, width};
		DrawFrequencyGrid(painter, axis, 0.0f, height);
		const auto toY = [&](f32 db) { return height * (1.0f - ToLevel(db)); };
		for (f32 db = std::floor(mBody.GetCeiling() / 12.0f) * 12.0f; db > mBody.GetFloor() + 6.0f; db -= 12.0f) {
			painter.Horizontal(toY(db), 0.0f, width, theme::kGridSub);
			painter.Text({4.0f, toY(db), 34.0f, 13.0f}, std::format("{:g}", db), {.size = theme::kFontCaption, .paint = theme::kTextDim});
		}
		const u32 traces = mBody.GetChannels() == analyzer::Mono ? 1 : 2;
		const f32 step = width / (f32)(AnalyzerReadout::kPoints - 1);
		for (u32 trace = traces; trace-- > 0;) {
			const std::vector<f32>& levels = mBody.mReadout->GetSpectrum(trace);
			std::vector<Vec2> line(levels.size());
			for (usize i = 0; i < levels.size(); ++i) {
				line[i] = Vec2((f32)i * step, toY(levels[i]));
				if (line[i].y < height)
					painter.Column(((f32)i - 0.5f) * step, step, line[i].y, height, trace == 0 ? theme::kSpectrumFill : theme::kSpectrumFillCool);
			}
			painter.Lines(line, 1.0f, trace == 0 ? theme::kText : theme::kGraphCool);
			if (mBody.GetSetting("hold", 1.0) > 0.5) {
				const std::vector<f32>& held = mBody.mReadout->GetHeldSpectrum(trace);
				for (usize i = 0; i < held.size(); ++i)
					line[i] = Vec2((f32)i * step, toY(held[i]));
				painter.Lines(line, 1.0f, trace == 0 ? theme::kSpectrumEdge : theme::kSpectrumEdgeCool);
			}
		}
		if (!IsHovered())
			return;
		const Vec2 mouse = GetMouse();
		const f64 frequency = axis.ToValue(mouse.x);
		const usize nearest = (usize)std::clamp(std::round(mouse.x / step), 0.0f, (f32)AnalyzerReadout::kPoints - 1.0f);
		painter.Vertical(mouse.x, 0.0f, height, WithAlpha(theme::kAccent, 0.5f));
		const std::string text = std::format("{}   {}   {:.1f} dB", FormatHertz(frequency), DescribeFrequency(frequency), mBody.mReadout->GetSpectrum(0)[nearest]);
		const TextLook look = {.size = theme::kFontCaption, .paint = theme::kText};
		const f32 plate = painter.Measure(text, look).x + 12.0f;
		const f32 x = mouse.x + 10.0f + plate > width ? mouse.x - 10.0f - plate : mouse.x + 10.0f;
		painter.Fill({x, 5.0f, plate, 18.0f}, theme::kOverlay, theme::kRadius);
		painter.Text({x, 5.0f, plate, 18.0f}, text, look, Align::Center);
	}

	void AnalyzerBody::Picture::DrawSonogram(Painter& painter) {
		const f32 width = painter.GetWidth();
		const f32 height = painter.GetHeight();
		constexpr f32 kSteps = 31.0f;
		std::array<Paint, 32> paints;
		for (usize i = 0; i < paints.size(); ++i) {
			const f32 level = (f32)i / kSteps;
			paints[i] = level < 0.5f ? Mix(theme::kSonogramLow, theme::kSonogramMiddle, level * 2.0f) : Mix(theme::kSonogramMiddle, theme::kSonogramHigh, level * 2.0f - 1.0f);
		}
		painter.Fill(painter.GetArea(), theme::kSonogramLow);
		const std::vector<f32>& cells = mBody.mReadout->GetSpectrogram();
		const f32 cellWidth = width / (f32)AnalyzerReadout::kColumns;
		const f32 cellHeight = height / (f32)AnalyzerReadout::kRows;
		for (usize column = 0; column < AnalyzerReadout::kColumns; ++column) {
			const f32* const levels = &cells[(mBody.mReadout->GetFirstColumn() + column) % AnalyzerReadout::kColumns * AnalyzerReadout::kRows];
			const auto toStep = [&](usize row) { return (usize)(ToLevel(levels[row]) * kSteps); };
			usize start = 0;
			for (usize row = 1; row <= AnalyzerReadout::kRows; ++row) {
				if (row < AnalyzerReadout::kRows && toStep(row) == toStep(start))
					continue;
				if (toStep(start) > 0)
					painter.Column((f32)column * cellWidth, cellWidth + painter.GetPixel(), height - (f32)row * cellHeight, height - (f32)start * cellHeight, paints[toStep(start)]);
				start = row;
			}
		}
		const LogAxis axis = {analyzer::kMinFrequency, analyzer::kMaxFrequency, height, -height};
		for (const f64 frequency : {100.0, 1000.0, 10000.0}) {
			const f32 y = (f32)axis.ToPosition(frequency);
			painter.Horizontal(y, 0.0f, width, theme::kGridBar);
			painter.Text({4.0f, y - 14.0f, 30.0f, 13.0f}, screen::FormatTick(frequency), {.size = theme::kFontCaption, .paint = theme::kTextMuted});
		}
		if (IsHovered()) {
			const f64 frequency = axis.ToValue(GetMouse().y);
			painter.Horizontal(GetMouse().y, 0.0f, width, WithAlpha(theme::kAccent, 0.5f));
			painter.Text({width - 150.0f, 4.0f, 144.0f, 14.0f}, std::format("{}   {}", FormatHertz(frequency), DescribeFrequency(frequency)), {.size = theme::kFontCaption, .paint = theme::kText}, Align::End);
		}
	}

	void AnalyzerBody::Picture::DrawStereo(Painter& painter) {
		const f32 height = painter.GetHeight();
		const f32 side = std::min(height - 20.0f, painter.GetWidth() * 0.42f);
		const f32 x = 4.0f + side / 2.0f;
		const f32 y = 2.0f + side / 2.0f;
		const f32 radius = side / 2.0f - 3.0f;
		const f32 slant = radius * 0.7071f;
		const TextLook small = {.size = theme::kFontCaption, .paint = theme::kTextDim};

		painter.Ring(x, y, radius, 1.0f, theme::kGridBar);
		painter.Vertical(x, y - radius, y + radius, theme::kGridBar);
		painter.Horizontal(y, x - radius, x + radius, theme::kGridBar);
		painter.Line(Vec2(x - slant, y - slant), Vec2(x + slant, y + slant), 1.0f, theme::kGridBeat);
		painter.Line(Vec2(x + slant, y - slant), Vec2(x - slant, y + slant), 1.0f, theme::kGridBeat);
		painter.Text({6.0f, 3.0f, 12.0f, 13.0f}, "L", small);
		painter.Text({side - 8.0f, 3.0f, 12.0f, 13.0f}, "R", small, Align::End);
		const f32 dot = 1.5f;
		for (usize i = 0; i < mBody.mTrace[0].size(); ++i) {
			const f32 left = mBody.mTrace[0][i];
			const f32 right = mBody.mTrace[1][i];
			const f32 px = x + std::clamp((left - right) * 0.7071f, -1.0f, 1.0f) * radius;
			const f32 py = y - std::clamp((left + right) * 0.7071f, -1.0f, 1.0f) * radius;
			painter.Column(px, dot, py, py + dot, WithAlpha(theme::kGraphCurve, 0.1f + 0.65f * (f32)i / kTraceFrames));
		}

		const f32 correlation = mBody.mLevels.correlation;
		const ui::Rect meter(4.0f, side + 5.0f, side, 11.0f);
		const f32 middle = meter.x + meter.w / 2.0f;
		const f32 end = middle + correlation * meter.w / 2.0f;
		painter.Fill(meter, theme::kMeterGround);
		painter.Fill({std::min(middle, end), meter.y, std::abs(end - middle), meter.h}, GetCorrelationPaint(correlation));
		painter.Vertical(middle, meter.y, meter.y + meter.h, theme::kBorderStrong);
		painter.Text({meter.x + 4.0f, meter.y - 1.0f, 40.0f, 13.0f}, std::format("{:+.2f}", correlation), {.size = theme::kFontCaption, .paint = theme::kText});

		const f32 left = side + 40.0f;
		const f32 right = painter.GetWidth() - 6.0f;
		const f32 center = (left + right) / 2.0f;
		const f32 row = (height - 16.0f) / (f32)AnalyzerReadout::kBands;
		painter.Vertical(center, 2.0f, height - 14.0f, theme::kGridBar);
		for (usize i = 0; i < AnalyzerReadout::kBands; ++i) {
			const AnalyzerReadout::Band& band = mBody.mReadout->GetBands()[AnalyzerReadout::kBands - 1 - i];
			const f32 top = 2.0f + row * (f32)i;
			const f32 to = center + band.correlation * (right - left) / 2.0f;
			painter.Fill({std::min(center, to), top + 1.0f, std::max(std::abs(to - center), 1.0f), row - 2.0f}, WithAlpha(GetCorrelationPaint(band.correlation), 0.1f + 0.85f * ToLevel(band.levelDb)));
			painter.Text({side + 12.0f, top, 26.0f, row}, screen::FormatTick(std::round(band.low >= 1000.0 ? band.low / 100.0 : band.low) * (band.low >= 1000.0 ? 100.0 : 1.0)), small);
		}
		painter.Text({left, height - 15.0f, 60.0f, 13.0f}, "cancels", small);
		painter.Text({center - 30.0f, height - 15.0f, 60.0f, 13.0f}, "wide", small, Align::Center);
		painter.Text({right - 60.0f, height - 15.0f, 60.0f, 13.0f}, "mono", small, Align::End);
	}

	void AnalyzerBody::Picture::DrawLoudness(Painter& painter) {
		constexpr usize kColumns = 4;
		constexpr usize kRows = 3;
		constexpr f32 kGap = 5.0f;
		const f32 width = (painter.GetWidth() - kGap * (kColumns - 1)) / (f32)kColumns;
		const f32 height = (painter.GetHeight() - kGap * (kRows - 1)) / (f32)kRows;
		usize at = 0;
		const auto cell = [&](const char* name, const std::string& value, f32 fill, Paint paint, const char* hint) {
			const ui::Rect box((width + kGap) * (f32)(at % kColumns), (height + kGap) * (f32)(at / kColumns), width, height);
			++at;
			painter.Fill(box, theme::kGraphGround, theme::kRadius);
			painter.Text({box.x + 6.0f, box.y + 3.0f, width - 8.0f, 13.0f}, name, {.size = theme::kFontCaption, .paint = theme::kTextMuted});
			painter.Text({box.x + 6.0f, box.y + 15.0f, width - 8.0f, std::max(height - 25.0f, 14.0f)}, value, {.size = theme::kFontTime, .paint = theme::kText});
			const ui::Rect bar(box.x + 6.0f, box.y + height - 7.0f, width - 12.0f, 3.0f);
			painter.Fill(bar, theme::kMeterGround);
			painter.Fill({bar.x, bar.y, bar.w * std::clamp(fill, 0.0f, 1.0f), bar.h}, paint);
			if (IsHovered() && box.Contains(GetMouse()))
				SetHint(hint);
		};
		const Levels& levels = mBody.mLevels;
		const auto loudness = [&](const char* name, f32 value, const char* hint) {
			const f32 fill = (value + 40.0f) / 40.0f;
			cell(name, value <= dsp::kNoLoudness + 1.0f ? "-" : std::format("{:.1f}", value), fill, GetMeterPaint(fill), hint);
		};
		const auto peak = [&](const char* name, f32 value, bool warns, const char* hint) {
			const f32 fill = (value + 60.0f) / 60.0f;
			cell(name, value < -100.0f ? "-" : std::format("{:.1f}", value), fill, warns && value > -1.0f ? theme::kDanger : GetMeterPaint(fill), hint);
		};
		loudness("Momentary LUFS", levels.momentary, "Last 0.4 s");
		loudness("Short LUFS", levels.shortTerm, "Last 3 s");
		loudness("Integrated LUFS", levels.integrated, "Since the last reset (without quiet parts).\nStreaming services play songs at about -14");
		cell("Range LU", std::format("{:.1f}", levels.range), levels.range / 20.0f, theme::kAccent, "Difference between quiet/loud parts");
		peak("Peak L", levels.peak[0], false, "Current peak (samples + between)");
		peak("Peak R", levels.peak[1], false, "Current peak (samples + between)");
		peak("True Peak L", levels.held[0], true, "Highest peak since the last reset (samples + between).\nAn MP3 may clip above -1 dB");
		peak("True Peak R", levels.held[1], true, "Highest peak since the last reset (samples + between).\nAn MP3 may clip above -1 dB");
		peak("RMS L", levels.level[0], false, "Average level");
		peak("RMS R", levels.level[1], false, "Average level");
		cell("Crest dB", std::format("{:.1f}", levels.crest), levels.crest / 24.0f, theme::kGraphCool, "Peak level above average (lower = more compressed)");
		cell("DC Offset", std::format("{:.4f}", levels.offset), levels.offset * 100.0f, levels.offset > 0.01f ? theme::kDanger : theme::kMeterLow, "Distance of the wave from 0 (costs headroom)");
	}

	void AnalyzerBody::Picture::DrawScope(Painter& painter) {
		const f32 width = painter.GetWidth();
		const f32 height = painter.GetHeight();
		const f32 middle = height / 2.0f;
		painter.Horizontal(middle, 0.0f, width, theme::kGridBar);
		for (u32 part = 1; part < 4; ++part)
			painter.Vertical(width * (f32)part / 4.0f, 0.0f, height, theme::kGridBeat);
		const usize columns = (usize)std::max(width * painter.GetScale(), 1.0f);
		const f32 pixel = painter.GetPixel();
		for (usize side = 2; side-- > 0;) {
			const std::vector<f32>& wave = mBody.mScope[side];
			if (wave.empty())
				continue;
			const Paint paint = WithAlpha(side == 0 ? theme::kGraphCurve : theme::kGraphCool, 0.85f);
			if (wave.size() < columns) {
				std::vector<Vec2> points(wave.size());
				for (usize i = 0; i < wave.size(); ++i)
					points[i] = Vec2((f32)i * width / (f32)(wave.size() - 1), middle - std::clamp(wave[i], -1.0f, 1.0f) * middle);
				painter.Lines(points, 1.2f, paint);
				continue;
			}
			for (usize column = 0; column < columns; ++column) {
				const usize first = wave.size() * column / columns;
				const usize last = std::min(std::max(wave.size() * (column + 1) / columns, first + 1) + 1, wave.size());
				const auto [low, high] = std::minmax_element(wave.begin() + (i64)first, wave.begin() + (i64)last);
				const f32 top = middle - std::clamp(*high, -1.0f, 1.0f) * middle;
				painter.Column((f32)column * pixel, pixel, top, std::max(middle - std::clamp(*low, -1.0f, 1.0f) * middle, top + pixel), paint);
			}
		}
	}
}
