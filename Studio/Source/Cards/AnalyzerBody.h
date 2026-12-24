#pragma once

#include "Cards/CardBody.h"
#include "Devices/Analyzer.h"
#include "Screen/LogAxis.h"

#include <array>

namespace daw {
	class AnalyzerBody final : public CardBody {
	public:
		AnalyzerBody(Studio& studio, ElementHandle parent, DeviceID device);

		f32 GetWidth() const override { return 480.0f; }
		void Update(const Device& device) override;
	private:
		enum class View : u8 {
			Spectrum,
			Sonogram,
			Stereo,
			Loudness,
			Scope,
			Count
		};
		class Picture final : public Canvas {
		public:
			Picture(AnalyzerBody& body, ElementHandle parent) : Canvas(body.mKit, parent, "graph"), mBody(body) {}
		protected:
			void Draw(Painter& painter) override;
		private:
			f32 ToLevel(f32 db) const;
			void DrawSpectrum(Painter& painter);
			void DrawSonogram(Painter& painter);
			void DrawStereo(Painter& painter);
			void DrawLoudness(Painter& painter);
			void DrawScope(Painter& painter);

			AnalyzerBody& mBody;
		};
		std::unique_ptr<ChoiceBox> MakeChoice(ElementHandle parent, const char* setting, f64 fallback, std::vector<std::pair<std::string, f64>> choices, const char* tooltip);
		View GetView() const { return (View)std::clamp(GetSetting("view", 0.0), 0.0, (f64)View::Count - 1.0); }
		u32 GetChannels() const { return (u32)std::clamp(GetSetting("channel", 0.0), 0.0, (f64)analyzer::ChannelModeCount - 1.0); }
		f32 GetFloor() const { return (f32)GetSetting("floor", -96.0); }
		f32 GetCeiling() const { return (f32)GetSetting("ceiling", 6.0); }
		void Capture(f64 passed);

		AnalyzerReadout* mReadout = nullptr;
		bool mFrozen = false;
		f64 mSeconds = 0.0;

		std::array<std::vector<f32>, 2> mTrace;
		std::array<std::vector<f32>, 2> mScope;
		struct Levels {
			f32 momentary = 0.0f;
			f32 shortTerm = 0.0f;
			f32 integrated = 0.0f;
			f32 range = 0.0f;
			std::array<f32, 2> peak{};
			std::array<f32, 2> held{};
			std::array<f32, 2> level{};
			f32 crest = 0.0f;
			f32 offset = 0.0f;
			f32 correlation = 1.0f;
		};
		Levels mLevels;

		std::array<ElementHandle, (usize)View::Count> mTabs;
		std::unique_ptr<Picture> mPicture;
		std::unique_ptr<ChoiceBox> mChannels;
		std::unique_ptr<ChoiceBox> mTilt;
		ElementHandle mHold;
		std::unique_ptr<ChoiceBox> mFloor;
		std::unique_ptr<ChoiceBox> mTrigger;
		std::unique_ptr<ValueBox> mWindow;
		ElementHandle mNote;
		ElementHandle mFreeze;
	};
}
