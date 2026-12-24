#pragma once

#include "DSP/Biquad.h"
#include "DSP/FFT.h"
#include "DSP/Halfband.h"
#include "DSP/Math.h"
#include "Devices/DeviceParams.h"
#include "Devices/Processor.h"

#include <array>

namespace daw {
	namespace eqeight {
		inline constexpr f64 kMinFrequency = 10.0;
		inline constexpr f64 kMaxFrequency = 22000.0;
		inline constexpr f64 kMaxGainDb = 15.0;
		inline constexpr u32 kMaxSections = 4;
		inline constexpr u32 kAllBands = 0xFFFFFFFF;

		bool UsesGain(u32 type);

		void GetResponseDb(std::span<const f64> values, u32 set, u32 band, f64 rate, std::span<const f64> frequencies, std::span<f32> outDb);
	}

	class EQMonitor : public DeviceMonitor {
	public:
		static constexpr usize kTapFrames = 8192;

		AudioTap output{kTapFrames};
		std::atomic<i32> audition{-1};
	};

	class EQReadout {
	public:
		static constexpr usize kPoints = 240;
		static constexpr f32 kFloorDb = -140.0f;

		void Refresh(const EQMonitor& monitor, f64 rate, f64 seconds);
		const std::vector<f32>& GetSpectrum() const { return mSpectrum; }
	private:
		static constexpr usize kTransform = 4096;

		dsp::FFT mTransform{kTransform};
		std::vector<f32> mSpectrum = std::vector<f32>(kPoints, kFloorDb);
	};

	class EQEightProcessor : public BuiltInProcessor {
	public:
		EQEightProcessor() : BuiltInProcessor("EQEight") {}

		u32 GetLatency(const Device& device) const override;
		std::shared_ptr<DeviceMonitor> GetMonitor() const override { return mMonitor; }
	protected:
		void UpdateValues(bool snap) override;
		void ResetState() override;
		void Render(ProcessContext& context, u32 begin, u32 end) override;
	private:
		struct Band {
			u32 type = eqeight::Bell;
			f64 frequency = 1000.0;
			f64 gainDb = 0.0;
			f64 q = 0.71;
			dsp::Ramp mix;
			std::array<dsp::Biquad, eqeight::kMaxSections> sections;
			u32 sectionCount = 0;

			bool IsHeard() const { return mix.IsMoving() || mix.GetTarget() != 0.0f; }
		};
		struct Memory {
			std::array<__m128d, eqeight::kMaxSections> z1{};
			std::array<__m128d, eqeight::kMaxSections> z2{};
		};

		f64 GetFilterRate() const { return GetRate() * (mOversample ? 2.0 : 1.0); }
		u32 GetSet(u32 channel) const { return mMode == eqeight::Stereo ? 0 : channel; }
		bool Glide(u32 set, u32 index, bool snap);
		void Design(Band& band);
		void Forget(u32 set, u32 index);
		void RunBands(__m128d* signal, u32 count, u32 perFrame);
		void RunFading(__m128d* signal, u32 count, u32 perFrame);
		void Audition(ProcessContext& context, u32 begin, u32 end, u32 target);

		std::shared_ptr<EQMonitor> mMonitor = std::make_shared<EQMonitor>();
		std::array<std::array<Band, eqeight::kBands>, eqeight::kSets> mBands;
		std::array<Memory, eqeight::kBands> mMemory;
		u32 mGliding = 0;
		u32 mUntilGlide = 0;
		u32 mMode = eqeight::Stereo;
		bool mOversample = false;
		dsp::Ramp mGain;
		std::array<dsp::Halfband, 2> mUp;
		std::array<dsp::Halfband, 2> mDown;
		std::array<std::array<dsp::BiquadState, 2>, 2> mAudition{};
		bool mTapped = false;
	};
}
