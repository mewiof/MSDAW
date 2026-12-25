#include "Views/TransportBar.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		u32 ToDivision(f64 value, u32 largest) {
			return std::clamp(std::bit_floor((u32)std::max(value, 1.0) * 4 / 3), 1u, largest);
		}
	}

	TransportBar::TransportBar(Studio& studio, ElementHandle parent) : View(studio) {
		const ElementHandle bar = mKit.Box(parent, "transport");
		mPlay = AddSwitch(bar, Icon::Play, Command::TogglePlay, "Play from the marker (Space). Pause returns to it");
		IconButton(mKit, bar, Icon::Stop, "Stop and return to the start", [this] { mStudio.Run(Command::Stop); });
		mRecord = AddSwitch(bar, Icon::Record, Command::ToggleRecord, "Record notes to the selected track (F9)", theme::kRecording);
		mLoop = AddSwitch(bar, Icon::Loop, Command::ToggleLoop, "Loop the selected time range");
		mFollow = AddSwitch(bar, Icon::Follow, Command::ToggleFollow, "Follow: keep the playhead in view while playing");
		mMetronome = AddSwitch(bar, Icon::Metronome, Command::ToggleMetronome, "Metronome");
		AddRule(bar);
		mReadout = std::make_unique<Readout>(studio, bar);
		AddRule(bar);

		mKit.Label(bar, "BPM", "bar-caption");
		mTempo = std::make_unique<ValueBox>(studio, bar, std::make_unique<NumberSource>(MakeCount("BPM", 1, 2, 1), [] { return 1.0; }, [](f64, const Gesture&) {}), "value-box bar-tempo");
		mTempo->wheels = true;
		const ElementHandle tap = mKit.Button(bar, "Tap", [this] { mStudio.Run(Command::TapTempo); }, "button bar-button");
		GetContext().SetTooltip(tap, "Click 4+ times in time to set the tempo");
		mBeats = AddNumber(bar, MakeCount("Beats", 1, 32, 4), "Beats per bar", [this] { return (f64)mDocument.Get().signature.numerator; }, [this](f64 value, const Gesture& gesture) {
			Change(gesture, "Time Signature", [&](Draft& draft) { draft.EditProject().signature.numerator = (u32)value; });
		});
		mKit.Label(bar, "/", "bar-slash");
		mBeatUnit = AddNumber(bar, MakeCount("Beat", 1, 32, 4), "Note value of a beat", [this] { return (f64)mDocument.Get().signature.denominator; }, [this](f64 value, const Gesture& gesture) {
			Change(gesture, "Time Signature", [&](Draft& draft) { draft.EditProject().signature.denominator = ToDivision(value, 32); });
		});
		AddRule(bar);

		mKit.Label(bar, "Grid", "bar-caption");
		GridControl::Settings grid;
		grid.get = [this] { return mDocument.view.grid; };
		grid.set = [this](const GridSetting& setting) { mDocument.view.grid = setting; };
		grid.getScale = [this] { return mDocument.view.pixelsPerBeat; };
		grid.number = "value-box bar-number";
		grid.slash = "bar-slash";
		grid.button = "button bar-button";
		mGrid = std::make_unique<GridControl>(studio, bar, std::move(grid));
		AddRule(bar);

		mKeyboard = AddSwitch(bar, Icon::Keyboard, Command::ToggleKeyboard, "");
		mAutomation = IconButton(mKit, bar, Icon::Automation, "", [this] { mStudio.Run(Command::ShowLastParameter); });
		mRestore = AddSwitch(bar, Icon::Reset, Command::RestoreAutomation, "Automation is off for parameters you moved. Click to restore", theme::kAutomation);
		mKit.Box(bar, "fill");
		mAudio = std::make_unique<AudioCell>(*this, bar);
	}

	IconButton TransportBar::AddSwitch(ElementHandle parent, Icon icon, Command command, std::string_view tooltip, Paint lit) {
		IconButton::Look look;
		look.lit = lit;
		return IconButton(mKit, parent, icon, tooltip, [this, command] { mStudio.Run(command); }, look);
	}

	std::unique_ptr<ValueBox> TransportBar::AddNumber(ElementHandle parent, ParamSpec spec, std::string_view tooltip, std::function<f64()> get, NumberSource::Setter set) {
		std::unique_ptr<ValueBox> box = std::make_unique<ValueBox>(mStudio, parent, std::make_unique<NumberSource>(std::move(spec), std::move(get), std::move(set)), "value-box bar-number");
		box->SetFilled(false);
		box->wheels = true;
		GetContext().SetTooltip(box->GetElement(), tooltip);
		return box;
	}

	void TransportBar::Update() {
		const bool playing = mEngine.IsPlaying();
		mPlay.SetIcon(playing ? Icon::Pause : Icon::Play);
		mPlay.SetOn(playing);
		mRecord.SetOn(mStudio.IsOn(Command::ToggleRecord));
		mRecord.SetEnabled(mStudio.CanRun(Command::ToggleRecord));
		mLoop.SetOn(mDocument.view.loopEnabled);
		mFollow.SetOn(mPreferences.follow);
		mMetronome.SetOn(mPreferences.metronome);
		mRestore.SetOn(mEngine.HasOverrides());
		mRestore.SetEnabled(mEngine.HasOverrides());

		const LiveKeys& keys = mStudio.GetLive().GetKeys();
		mKeyboard.SetOn(mPreferences.computerKeyboard);
		mKeyboard.SetTooltip(std::format("Play notes on the computer's keyboard (M)\nOctave {} (Z/X)\nVelocity {} (C/V)", keys.GetOctave(), keys.GetVelocity()));
		const ParamRef& last = mSession.GetControls().GetLastEdited();
		mAutomation.SetEnabled((bool)last.owner);
		mAutomation.SetTooltip(last.owner ? std::format("Show automation of {}", mSession.GetControls().Describe(last)) : "Show automation of the last moved parameter");

		if (const TrackID master = mDocument.Get().master->id; master != mMaster) {
			mMaster = master;
			mTempo->SetSource(std::make_unique<ParamSource>(mStudio, ParamRef{master, (ParamKey)MixerParam::BPM, "BPM"}));
		}
		mGrid->Update();
		mAudio->Update();
	}

	void TransportBar::Readout::Draw(Painter& painter) {
		const f64 beat = mStudio.GetSession().GetEngine().GetBeat();
		const ui::Rect area = painter.GetArea();
		painter.Fill(area, theme::kWell, theme::kRadius);
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
		const f32 half = std::round(area.w * 0.48f);
		painter.Text({8.0f, 0.0f, half - 8.0f, area.h}, grid::FormatPosition(beat, mStudio.GetProject().signature), {.size = theme::kFontTime, .paint = theme::kText, .weight = 600});
		painter.Text({half, 0.0f, area.w - half - 8.0f, area.h}, grid::FormatTime(mStudio.GetTempo().GetSeconds(beat)), {.size = theme::kFontBody, .paint = theme::kTextMuted}, Align::End);
	}

	void TransportBar::AudioCell::Update() {
		const AudioEngine& engine = mBar.mEngine;
		const f32 load = mBar.mAudioRunning ? engine.GetLoad() : 0.0f;
		mLoad = load > mLoad ? load : mLoad + (load - mLoad) * 0.05f;
		if (engine.GetFaults() != mFaults) {
			mFaults = engine.GetFaults();
			mFaulted = mBar.mStudio.GetSeconds();
		}
		std::string tip = !mBar.mAudioRunning ? "No sound device" : std::format("{:.0f} Hz, load {:.0f}%\n{} dropout(s)", engine.GetSampleRate(), mLoad * 100.0f, mFaults);
		if (tip != mTip)
			mBar.GetContext().SetTooltip(GetElement(), mTip = std::move(tip));
	}

	void TransportBar::AudioCell::Draw(Painter& painter) {
		const f32 height = painter.GetHeight();
		const bool late = mBar.mStudio.GetSeconds() - mFaulted < 1.0;
		painter.Disc(6.0f, height / 2.0f, 4.0f, !mBar.mAudioRunning || late ? theme::kDanger : theme::kSuccess);
		painter.Text({16.0f, 0.0f, 36.0f, height}, "Audio", {.size = theme::kFontCaption, .paint = theme::kTextMuted});
		if (mBar.mAudioRunning)
			painter.Text({52.0f, 0.0f, painter.GetWidth() - 52.0f, height}, std::format("{:.0f}%", mLoad * 100.0f), {.size = theme::kFontCaption, .paint = mLoad > 0.85f ? theme::kDanger : theme::kText}, Align::End);
	}
}
