#pragma once

#include "DSP/Math.h"
#include "Devices/DeviceParams.h"
#include "Devices/Processor.h"

#include <array>

namespace daw {
	namespace phaser {
		inline constexpr f64 kMinFrequency = 40.0;
		inline constexpr f64 kMaxFrequency = 15000.0;

		void GetResponseDb(std::span<const f64> values, f64 rate, std::span<const f64> frequencies, std::span<f32> outDb);

		u32 GetSectionFrequencies(std::span<const f64> values, f64 center, f64 rate, std::span<f64, kMaxPoles> out);

		f32 GetShape(u32 shape, f64 phase);
	}

	class PhaserMonitor : public DeviceMonitor {
	public:
		std::array<std::atomic<f32>, 2> frequency{1050.0f, 1050.0f};
		std::atomic<f32> envelope{0.0f};
	};

	class PhaserProcessor : public BuiltInProcessor {
	public:
		PhaserProcessor() : BuiltInProcessor("Phaser") {}

		std::shared_ptr<DeviceMonitor> GetMonitor() const override { return mMonitor; }
	protected:
		void UpdateValues(bool snap) override;
		void ResetState() override;
		void Render(ProcessContext& context, u32 begin, u32 end) override;
	private:
		struct Section {
			f32 c1 = 0.0f;
			f32 c2 = 0.0f;
			f32 x1 = 0.0f;
			f32 x2 = 0.0f;
			f32 y1 = 0.0f;
			f32 y2 = 0.0f;
		};
		struct Channel {
			std::array<Section, phaser::kMaxPoles> sections;
			f32 feedback = 0.0f;
			f64 phase = 0.0;
			i64 randomCycle = -1;
			f32 random = 0.0f;
		};

		void Modulate(Channel& channel, u32 index);
		f32 Run(Channel& channel, f32 input);

		std::shared_ptr<PhaserMonitor> mMonitor = std::make_shared<PhaserMonitor>();
		std::array<Channel, 2> mChannels;
		dsp::Random mRandom;
		f32 mEnvelope = 0.0f;
		u32 mUntilModulation = 0;

		u32 mSectionCount = 0;
		f32 mAttackStep = 0.0f;
		f32 mReleaseStep = 0.0f;
		dsp::Ramp mFeedback;
		dsp::Ramp mWet;
	};
}
