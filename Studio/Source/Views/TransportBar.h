#pragma once

#include "App/View.h"
#include "Kit/Canvas.h"
#include "Views/GridControl.h"

#include <memory>

namespace daw {
	class TransportBar : View {
	public:
		TransportBar(Studio& studio, ElementHandle parent);

		void Update();
		void SetAudioRunning(bool running) { mAudioRunning = running; }
	private:
		IconButton AddSwitch(ElementHandle parent, Icon icon, Command command, std::string_view tooltip, Paint lit = theme::kAccent);
		void AddRule(ElementHandle parent) { mKit.Box(parent, "bar-rule"); }
		std::unique_ptr<ValueBox> AddNumber(ElementHandle parent, ParamSpec spec, std::string_view tooltip, std::function<f64()> get, NumberSource::Setter set);

		class Readout : public Canvas {
		public:
			Readout(Studio& studio, ElementHandle parent) : Canvas(studio.GetKit(), parent, "readout"), mStudio(studio) {}
		protected:
			void Draw(Painter& painter) override;
		private:
			Studio& mStudio;
		};

		class AudioCell : public Canvas {
		public:
			AudioCell(TransportBar& bar, ElementHandle parent) : Canvas(bar.mKit, parent, "audio-cell"), mBar(bar) {}
			void Update();
		protected:
			void Draw(Painter& painter) override;
		private:
			TransportBar& mBar;
			f32 mLoad = 0.0f;
			u32 mFaults = 0;
			f64 mFaulted = -100.0;
			std::string mTip;
		};

		IconButton mPlay;
		IconButton mRecord;
		IconButton mLoop;
		IconButton mFollow;
		IconButton mMetronome;
		IconButton mKeyboard;
		IconButton mAutomation;
		IconButton mRestore;
		std::unique_ptr<Readout> mReadout;
		std::unique_ptr<ValueBox> mTempo;
		std::unique_ptr<ValueBox> mBeats;
		std::unique_ptr<ValueBox> mBeatUnit;
		std::unique_ptr<GridControl> mGrid;
		std::unique_ptr<AudioCell> mAudio;
		TrackID mMaster;
		bool mAudioRunning = false;
	};
}
