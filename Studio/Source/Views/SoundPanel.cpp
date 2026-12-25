#include "Views/SoundPanel.h"

#include "Edit/ClipEdits.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		const std::vector<std::string> kModes = {"Beats", "Tones", "Texture", "Re-Pitch", "Complex", "Complex Pro"};

		ParamSpec MakeSpec(const char* label, f64 initial, f64 minimum, f64 maximum, ParamUnit unit = ParamUnit::None) {
			ParamSpec spec;
			spec.label = label;
			spec.initial = initial;
			spec.minimum = minimum;
			spec.maximum = maximum;
			spec.unit = unit;
			return spec;
		}
	}

	const AudioClip* SoundPanel::GetAudio() const {
		const ClipPlace place = find::ClipByID(mDocument.Get(), mClip);
		return place ? place.clip->GetAudio() : nullptr;
	}

	std::vector<ClipID> SoundPanel::GetTargets() const {
		std::vector<ClipID> clips = mWorkspace.clips.Get();
		if (std::ranges::find(clips, mClip) == clips.end())
			clips.push_back(mClip);
		return clips;
	}

	void SoundPanel::Edit(const Gesture& gesture, const std::string& label, const std::function<void(AudioClip&)>& change) {
		Change(gesture, label, [&](Draft& draft) { edits::EditAudioClips(draft, GetTargets(), [&](AudioClip& audio, const Clip&) { change(audio); }); });
	}

	std::unique_ptr<NumberSource> SoundPanel::MakeSource(ParamSpec spec, Getter get, Setter set, std::function<std::string(f64)> format) {
		const std::string label = spec.label;
		std::unique_ptr<NumberSource> source = std::make_unique<NumberSource>(std::move(spec), [this, get] {
			const AudioClip* audio = GetAudio();
			return audio ? get(*audio) : 0.0;
		}, [this, label, set](f64 value, const Gesture& gesture) { Edit(gesture, label, [&](AudioClip& audio) { set(audio, value); }); });
		source->format = std::move(format);
		return source;
	}

	std::unique_ptr<ValueBox> SoundPanel::AddBox(ElementHandle parent, const char* caption, const char* tooltip, std::unique_ptr<NumberSource> source) {
		std::unique_ptr<ValueBox> box = std::make_unique<ValueBox>(mStudio, parent, std::move(source), "value-box clip-box");
		box->SetCaption(caption);
		GetContext().SetTooltip(box->GetElement(), tooltip);
		return box;
	}

	ElementHandle SoundPanel::AddColumn(ElementHandle parent, const char* title) {
		const ElementHandle column = mKit.Box(parent, "clip-column");
		mKit.Label(column, title, "clip-title");
		return column;
	}

	SoundPanel::SoundPanel(Studio& studio, ElementHandle parent) : View(studio) {
		const ElementHandle warp = AddColumn(parent, "Time");
		const ElementHandle switches = mKit.Box(warp, "clip-row");
		mWarp = mKit.Button(switches, "Warp", [this] {
			const AudioClip* audio = GetAudio();
			const bool on = audio && !audio->warp.enabled;
			mDocument.Apply(on ? "Turn Warp On" : "Turn Warp Off", [&](Draft& draft) { edits::SetWarpEnabled(draft, GetTargets(), on); });
		}, "button half-button");
		GetContext().SetTooltip(mWarp, "Follow the song's tempo");
		mReverse = mKit.Button(switches, "Reverse", [this] { mDocument.Apply("Reverse", [&](Draft& draft) { edits::ReverseClips(draft, GetTargets()); }); }, "button half-button");
		GetContext().SetTooltip(mReverse, "Play backwards");
		mWarpBox = mKit.Box(warp, "column");
		ParamSpec modes = MakeSpec("Warp Mode", 0.0, 0.0, (f64)kModes.size() - 1.0, ParamUnit::Choice);
		modes.choices = kModes;
		mMode = std::make_unique<ChoiceBox>(studio, mWarpBox, MakeSource(modes, [](const AudioClip& audio) { return (f64)audio.warp.mode; }, [](AudioClip& audio, f64 value) { audio.warp.mode = (WarpMode)std::lround(value); }), "value-box clip-box");
		GetContext().SetTooltip(mMode->GetElement(), "Beats: drums\nTones: voices/single notes\nTexture: pads/noise\nRe-Pitch: pitch follows the tempo (like tape)\nComplex: full songs\nComplex Pro: full songs with vocals");
		const ElementHandle tempo = mKit.Box(mWarpBox, "clip-row");
		mTempo = std::make_unique<ValueBox>(studio, tempo, MakeSource(MakeSpec("Original Tempo", 120.0, 20.0, 999.0), [](const AudioClip& audio) { return audio.warp.bpm; }, [](AudioClip& audio, f64 value) { audio.warp.bpm = value; }, [](f64 value) { return std::format("{:g}", std::round(value * 100.0) / 100.0); }), "value-box fill");
		mTempo->SetCaption("BPM");
		GetContext().SetTooltip(mTempo->GetElement(), "Original tempo of the file");
		const auto factor = [&](const char* label, f64 times, const char* tooltip) {
			const ElementHandle button = mKit.Button(tempo, label, [this, times] { Edit({}, times > 1.0 ? "Double Tempo" : "Halve Tempo", [&](AudioClip& audio) { audio.warp.bpm *= times; }); }, "button clip-factor");
			GetContext().SetTooltip(button, tooltip);
		};
		factor("/2", 0.5, "Halve the tempo");
		factor("x2", 2.0, "Double the tempo");
		mEnvelope = AddBox(mWarpBox, "Envelope", "Decay of a hit before the next one", MakeSource(MakeSpec("Envelope", 0.5, 0.0, 1.0), [](const AudioClip& audio) { return (f64)audio.warp.envelope; }, [](AudioClip& audio, f64 value) { audio.warp.envelope = (f32)value; }));
		mGrain = AddBox(mWarpBox, "Grain", "Length of the grains", MakeSource(MakeSpec("Grain Size", 80.0, 20.0, 300.0, ParamUnit::Milliseconds), [](const AudioClip& audio) { return (f64)audio.warp.grainMs; }, [](AudioClip& audio, f64 value) { audio.warp.grainMs = (f32)value; }));
		mFluctuation = AddBox(mWarpBox, "Fluctuation", "Random offset of the grains", MakeSource(MakeSpec("Fluctuation", 0.0, 0.0, 1.0), [](const AudioClip& audio) { return (f64)audio.warp.fluctuation; }, [](AudioClip& audio, f64 value) { audio.warp.fluctuation = (f32)value; }));
		mFormants = AddBox(mWarpBox, "Formants", "Formants preserved on pitch changes", MakeSource(MakeSpec("Formants", 1.0, 0.0, 1.0), [](const AudioClip& audio) { return (f64)audio.warp.formants; }, [](AudioClip& audio, f64 value) { audio.warp.formants = (f32)value; }));
		mNote = mKit.Label(warp, "", "clip-note");

		const ElementHandle pitch = AddColumn(parent, "Pitch");
		ParamSpec semitones = MakeSpec("Transpose", 0.0, -48.0, 48.0, ParamUnit::Count);
		semitones.bipolar = true;
		mSemitones = std::make_unique<Knob>(studio, pitch, MakeSource(semitones, [](const AudioClip& audio) { return audio.semitones; }, [](AudioClip& audio, f64 value) { audio.semitones = value; }, [](f64 value) { return std::format("{:+.0f} st", value); }));
		GetContext().SetTooltip(mSemitones->GetElement(), "In semitones");
		ParamSpec cents = MakeSpec("Detune", 0.0, -100.0, 100.0, ParamUnit::Count);
		cents.bipolar = true;
		mDetune = AddBox(pitch, "Detune", "In cents", MakeSource(cents, [](const AudioClip& audio) { return audio.cents; }, [](AudioClip& audio, f64 value) { audio.cents = value; }, [](f64 value) { return std::format("{:+.0f} ct", value); }));
		mResetPitch = mKit.Button(pitch, "Reset Pitch", [this] {
			Edit({}, "Reset Pitch", [](AudioClip& audio) {
				audio.semitones = 0.0;
				audio.cents = 0.0;
			});
		}, "button clip-wide");

		const ElementHandle level = AddColumn(parent, "Level");
		ParamSpec gain = MakeSpec("Gain", 0.0, -36.0, 24.0, ParamUnit::Decibels);
		gain.bipolar = true;
		mGain = std::make_unique<Knob>(studio, level, MakeSource(gain, [](const AudioClip& audio) { return (f64)audio.gainDb; }, [](AudioClip& audio, f64 value) { audio.gainDb = (f32)value; }));
		const auto beats = [](f64 value) { return std::format("{:.2f} beats", value); };
		mFadeIn = AddBox(level, "In", "Fade in (or drag the clip's upper left corner)", MakeSource(MakeSpec("Fade In", 0.0, 0.0, 16.0), [](const AudioClip& audio) { return audio.fadeIn; }, [](AudioClip& audio, f64 value) { audio.fadeIn = value; }, beats));
		mFadeOut = AddBox(level, "Out", "Fade out (or drag the clip's upper right corner)", MakeSource(MakeSpec("Fade Out", 0.0, 0.0, 16.0), [](const AudioClip& audio) { return audio.fadeOut; }, [](AudioClip& audio, f64 value) { audio.fadeOut = value; }, beats));

		mWave = std::make_unique<WaveView>(studio, mKit.Box(parent, "column fill"));
	}

	void SoundPanel::Update(const Clip& clip) {
		mClip = clip.id;
		const AudioClip& audio = *clip.GetAudio();
		const WarpMode mode = audio.warp.mode;
		mKit.SetClass(mWarp, "button-on", audio.warp.enabled);
		mKit.SetClass(mReverse, "button-on", audio.reversed);
		mKit.SetShown(mWarpBox, audio.warp.enabled);
		mKit.SetShown(mEnvelope->GetElement(), mode == WarpMode::Beats);
		mKit.SetShown(mGrain->GetElement(), mode != WarpMode::Beats && mode != WarpMode::RePitch);
		mKit.SetShown(mFluctuation->GetElement(), mode == WarpMode::Texture);
		mKit.SetShown(mFormants->GetElement(), mode == WarpMode::ComplexPro);
		mKit.SetText(mNote, !audio.warp.enabled ? "Original speed" : mode == WarpMode::RePitch ? "Pitch follows the tempo" : "Pitch doesn't follow the tempo");

		const bool tape = audio.warp.enabled && mode == WarpMode::RePitch;
		mSemitones->SetEnabled(!tape);
		mDetune->SetEnabled(!tape);
		mKit.SetClass(mResetPitch, "button-off", tape || (audio.semitones == 0.0 && audio.cents == 0.0));
		mWave->Update(clip.id);
	}
}
