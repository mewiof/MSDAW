#pragma once

#include "DSP/Math.h"
#include "Devices/Processor.h"

namespace daw {
	class LimiterMonitor : public DeviceMonitor {
	public:
		f32 TakeGain() { return mGain.exchange(1.0f, std::memory_order_relaxed); }
		void Add(f32 gain) {
			if (gain < mGain.load(std::memory_order_relaxed))
				mGain.store(gain, std::memory_order_relaxed);
		}
	private:
		std::atomic<f32> mGain{1.0f};
	};

	class LimiterProcessor : public BuiltInProcessor {
	public:
		LimiterProcessor() : BuiltInProcessor("Limiter") {}

		u32 GetLatency(const Device& device) const override;
		std::shared_ptr<DeviceMonitor> GetMonitor() const override { return mMonitor; }
	protected:
		void PrepareBuffers() override;
		void UpdateValues(bool snap) override;
		void ResetState() override;
		void Render(ProcessContext& context, u32 begin, u32 end) override;
	private:
		struct Need {
			u64 frame = 0;
			f32 gain = 1.0f;
		};

		u32 GetWindow() const;
		void SetWindow(u32 window);
		f32 GetLowest(f32 needed);

		std::shared_ptr<LimiterMonitor> mMonitor = std::make_shared<LimiterMonitor>();
		dsp::Ramp mInputGain;
		f32 mReleaseStep = 0.0f;
		f32 mGain = 1.0f;

		std::vector<f32> mDelay[2];
		u32 mMask = 0;
		u64 mFrame = 0;

		std::vector<Need> mNeeds;
		u32 mFront = 0;
		u32 mCount = 0;

		std::vector<f32> mLowest;
		f64 mSum = 0.0;
		u32 mWindow = 0;
	};
}
