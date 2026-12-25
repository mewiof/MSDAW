#pragma once

#include "Devices/Processor.h"

#include <array>

namespace daw {
	namespace autosidechain {
		f32 GetEnvelope(std::span<const f64> values, f64 seconds, f32 start = 0.0f);
		f64 GetEnvelopeSeconds(std::span<const f64> values);
		f32 GetCycleStart(std::span<const f64> values, f64 cycleSeconds);
	}

	class SidechainMonitor : public DeviceMonitor {
	public:
		static constexpr u32 kPoints = 480;
		static constexpr f64 kPointsPerSecond = 240.0;

		struct Point {
			std::atomic<f32> detectorDb{-90.0f};
			std::atomic<f32> reductionDb{0.0f};
		};
		std::array<Point, kPoints> points;
		std::atomic<u32> write{0};

		std::atomic<f32> detectorDb{-90.0f};
		std::atomic<f32> reductionDb{0.0f};
		std::atomic<f32> phase{-1.0f};

		std::atomic<bool> listen{false};
	};

	class AutoSidechainProcessor : public BuiltInProcessor {
	public:
		AutoSidechainProcessor() : BuiltInProcessor("AutoSidechain") {}

		std::shared_ptr<DeviceMonitor> GetMonitor() const override { return mMonitor; }
	protected:
		void UpdateValues(bool snap) override;
		void ResetState() override;
		void Render(ProcessContext& context, u32 begin, u32 end) override;
	private:
		f32 Detect(f32 input);
		f32 Follow(f32 detectorDb);
		f32 Duck(f32 detectorDb);
		f32 Repeat(const PlayState& play, f64 beat);
		void Record(f32 detectorDb, f32 reductionDb);

		std::shared_ptr<SidechainMonitor> mMonitor = std::make_shared<SidechainMonitor>();

		f32 mHighPassStep = 0.0f;
		f32 mLowPassStep = 0.0f;
		f32 mAttackStep = 0.0f;
		f32 mReleaseStep = 0.0f;
		f64 mEnvelopeSeconds = 0.0;

		f32 mHighPass = 0.0f;
		f32 mLowPass = 0.0f;
		f32 mLevel = 0.0f;
		f32 mReductionDb = 0.0f;
		u32 mHoldLeft = 0;
		bool mArmed = true;
		u32 mRearmLeft = 0;
		f64 mPosition = -1.0;
		f32 mStart = 0.0f;
		f32 mPhase = -1.0f;

		u32 mPointLeft = 0;
		f32 mPointDetectorDb = -90.0f;
		f32 mPointReductionDb = 0.0f;
	};
}
