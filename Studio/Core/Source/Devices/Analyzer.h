#pragma once

#include "Base/Queue.h"
#include "DSP/FFT.h"
#include "DSP/Loudness.h"
#include "Devices/Processor.h"

#include <array>
#include <vector>

namespace daw {
	namespace analyzer {
		inline constexpr f64 kMinFrequency = 10.0;
		inline constexpr f64 kMaxFrequency = 22000.0;

		enum ChannelModes : u32 {
			LeftRight,
			MidSide,
			Mono,
			ChannelModeCount
		};

		enum Triggers : u32 {
			Free,
			Edge,
			Beat,
			TriggerCount
		};
	}

	class AnalyzerMonitor : public DeviceMonitor {
	public:
		static constexpr usize kTapFrames = 32768;

		AudioTap tap{kTapFrames};
		RingQueue<dsp::LoudnessStep, 1024> loudness;
		std::atomic<f64> sampleRate{48000.0};

		std::array<std::atomic<f32>, 2> peak{};
		std::array<std::atomic<f32>, 2> heldPeak{};
		std::array<std::atomic<f32>, 2> level{};
		std::array<std::atomic<f32>, 2> offset{};
		std::atomic<f32> correlation{1.0f};
		std::atomic<dsp::LoudnessStep> step{};

		std::atomic<f64> beat{0.0};
		std::atomic<f64> beatsPerFrame{0.0};

		std::atomic<bool> reset{false};
	};

	class AnalyzerProcessor : public BuiltInProcessor {
	public:
		AnalyzerProcessor() : BuiltInProcessor("Analyzer") {}

		std::shared_ptr<DeviceMonitor> GetMonitor() const override { return mMonitor; }
	protected:
		void PrepareBuffers() override;
		void ResetState() override;
		void Render(ProcessContext& context, u32 begin, u32 end) override;
	private:
		std::shared_ptr<AnalyzerMonitor> mMonitor = std::make_shared<AnalyzerMonitor>();
		dsp::LoudnessMeter mLoudness;
		std::array<dsp::TruePeakMeter, 2> mTruePeak;
		std::array<f32, 2> mHeldPeak{};
		std::array<f64, 2> mSquares{};
		std::array<f64, 2> mOffsets{};
		f64 mProduct = 0.0;
		f64 mLevelStep = 0.0;
		f64 mOffsetStep = 0.0;
	};

	class AnalyzerReadout {
	public:
		static constexpr usize kTransform = 4096;
		static constexpr usize kPoints = 240;
		static constexpr usize kBands = 10;
		static constexpr usize kRows = 96;
		static constexpr usize kColumns = 256;
		static constexpr f64 kColumnsPerSecond = 40.0;
		static constexpr f32 kFloorDb = -140.0f;

		struct Band {
			f64 low = 0.0;
			f64 high = 0.0;
			f32 correlation = 1.0f;
			f32 width = 0.0f;
			f32 levelDb = kFloorDb;
		};

		explicit AnalyzerReadout(std::shared_ptr<AnalyzerMonitor> monitor);

		void RefreshLoudness();
		void RefreshSpectrum(u32 channelMode, f32 tiltDb, f64 seconds);
		void RefreshCrest();
		void Clear();

		const std::vector<f32>& GetSpectrum(u32 trace) const { return mSpectrum[trace]; }
		const std::vector<f32>& GetHeldSpectrum(u32 trace) const { return mHeld[trace]; }
		const std::array<Band, kBands>& GetBands() const { return mBands; }
		const std::vector<f32>& GetSpectrogram() const { return mSpectrogram; }
		usize GetFirstColumn() const { return mColumn; }

		f32 GetMomentary() const;
		f32 GetShortTerm() const;
		f32 GetIntegrated() const { return mIntegrated; }
		f32 GetRange() const { return mRange; }
		f32 GetCrestDb() const { return mCrestDb; }

		u64 FindScopeStart(u32 trigger, usize frames) const;

		const AnalyzerMonitor& GetMonitor() const { return *mMonitor; }
	private:
		void MeasureBands();

		std::shared_ptr<AnalyzerMonitor> mMonitor;
		dsp::FFT mTransform{kTransform};
		std::vector<f32> mReal[2];
		std::vector<f32> mImaginary[2];
		std::vector<f32> mSpectrum[2];
		std::vector<f32> mHeld[2];
		std::array<Band, kBands> mBands;
		std::vector<f32> mSpectrogram;
		usize mColumn = 0;
		f64 mColumnTime = 0.0;
		dsp::LoudnessHistory mHistory;
		f32 mIntegrated = dsp::kNoLoudness;
		f32 mRange = 0.0f;
		f32 mCrestDb = 0.0f;
	};
}
