#pragma once

#include "App/View.h"
#include "Views/ValueControl.h"
#include "Views/WaveView.h"

#include <functional>
#include <memory>
#include <vector>

namespace daw {
	class SoundPanel final : View {
	public:
		SoundPanel(Studio& studio, ElementHandle parent);

		void Update(const Clip& clip);
	private:
		using Getter = std::function<f64(const AudioClip&)>;
		using Setter = std::function<void(AudioClip&, f64)>;

		std::unique_ptr<NumberSource> MakeSource(ParamSpec spec, Getter get, Setter set, std::function<std::string(f64)> format = {});
		std::unique_ptr<ValueBox> AddBox(ElementHandle parent, const char* caption, const char* tooltip, std::unique_ptr<NumberSource> source);
		ElementHandle AddColumn(ElementHandle parent, const char* title);
		const AudioClip* GetAudio() const;
		std::vector<ClipID> GetTargets() const;
		void Edit(const Gesture& gesture, const std::string& label, const std::function<void(AudioClip&)>& change);

		ClipID mClip;

		ElementHandle mWarp;
		ElementHandle mReverse;
		ElementHandle mWarpBox;
		std::unique_ptr<ChoiceBox> mMode;
		std::unique_ptr<ValueBox> mTempo;
		std::unique_ptr<ValueBox> mEnvelope;
		std::unique_ptr<ValueBox> mGrain;
		std::unique_ptr<ValueBox> mFluctuation;
		std::unique_ptr<ValueBox> mFormants;
		ElementHandle mNote;

		std::unique_ptr<Knob> mSemitones;
		std::unique_ptr<ValueBox> mDetune;
		ElementHandle mResetPitch;

		std::unique_ptr<Knob> mGain;
		std::unique_ptr<ValueBox> mFadeIn;
		std::unique_ptr<ValueBox> mFadeOut;

		std::unique_ptr<WaveView> mWave;
	};
}
