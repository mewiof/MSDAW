#include "DSP/Spectrum.h"
#include "Devices/EQEight.h"
#include "Rig.h"

namespace daw::test {
	namespace {
		struct Curve {
			std::vector<f64> values = MakeDevice("EQEight")->values;

			explicit Curve(u32 type, f64 frequency, f64 gain = 0.0, f64 q = 0.71, u32 set = 0) {
				for (u32 band = 0; band < eqeight::kBands * eqeight::kSets; ++band)
					values[eqeight::BandParam(0, band, eqeight::On)] = 0.0;
				Set(set, eqeight::Type, type);
				Set(set, eqeight::Frequency, frequency);
				Set(set, eqeight::Gain, gain);
				Set(set, eqeight::Q, q);
				Set(set, eqeight::On, 1.0);
			}

			void Set(u32 set, eqeight::BandField field, f64 value) { values[eqeight::BandParam(set, 3, field)] = value; }

			f32 At(f64 frequency, u32 set = 0, u32 band = eqeight::kAllBands) const {
				f32 level = 0.0f;
				eqeight::GetResponseDb(values, set, band, 48000.0, {&frequency, 1}, {&level, 1});
				return level;
			}

			Rig MakeRig() const {
				Rig rig("EQEight");
				rig.device->values = values;
				for (ParamKey key = 0; key < values.size(); ++key)
					rig.processor->SetValue(key, values[key]);
				return rig;
			}
		};
	}

	TEST(EQEight, DefaultDoesntChangeSamples) {
		Rig rig("EQEight");
		const Stereo in = MakeSine(4800, 440.0, 0.5);
		EXPECT_EQ(rig.Run(in).left, in.left);
	}

	TEST(EQEight, TapReceivesOutput) {
		Rig rig("EQEight");
		rig.Set("Gain", -6.0);
		EQMonitor& monitor = static_cast<EQMonitor&>(*rig.processor->GetMonitor());
		EQReadout readout;
		const auto getLevel = [&](f64 frequency) {
			usize nearest = 0;
			for (usize point = 0; point < EQReadout::kPoints; ++point) {
				const auto distance = [&](usize at) { return std::abs(std::log(dsp::spectrum::GetPointFrequency(at, EQReadout::kPoints, eqeight::kMinFrequency, eqeight::kMaxFrequency) / frequency)); };
				if (distance(point) < distance(nearest))
					nearest = point;
			}
			return readout.GetSpectrum()[nearest];
		};
		monitor.Watch();
		Stereo tone = MakeSine(9600, 1000.0, 0.5);
		std::ranges::fill(tone.left, 0.0f);
		rig.Run(tone);
		readout.Refresh(monitor, 48000.0, 0.016);
		EXPECT_NEAR(getLevel(1000.0), -12.0f, 1.0f);
		EXPECT_LT(getLevel(5000.0), -80.0f);
		monitor.Watch();
		rig.Run(MakeSine(9600, 1000.0, 0.0));
		readout.Refresh(monitor, 48000.0, 0.016);
		EXPECT_LT(getLevel(1000.0), -20.0f);
		EXPECT_GT(getLevel(1000.0), -60.0f);
	}

	TEST(EQEight, FilterShapes) {
		const Curve bell(eqeight::Bell, 1000.0, 6.0, 1.0);
		EXPECT_NEAR(bell.At(1000.0), 6.0f, 0.05f);
		EXPECT_NEAR(bell.At(40.0), 0.0f, 0.2f);
		const Curve low(eqeight::LowShelf, 200.0, 8.0);
		EXPECT_NEAR(low.At(20.0), 8.0f, 0.3f);
		EXPECT_NEAR(low.At(10000.0), 0.0f, 0.1f);
		const Curve high(eqeight::HighShelf, 4000.0, -8.0);
		EXPECT_NEAR(high.At(20000.0), -8.0f, 0.3f);
		EXPECT_NEAR(high.At(50.0), 0.0f, 0.1f);
		const Curve notch(eqeight::Notch, 1000.0, 0.0, 2.0);
		EXPECT_LT(notch.At(1000.0), -40.0f);
		EXPECT_NEAR(notch.At(250.0), 0.0f, 0.5f);
		EXPECT_NEAR(Curve(eqeight::LowCut12, 1000.0).At(250.0), -24.0f, 1.0f);
		EXPECT_NEAR(Curve(eqeight::LowCut48, 1000.0).At(250.0), -96.0f, 2.0f);
		EXPECT_NEAR(Curve(eqeight::HighCut12, 1000.0).At(1000.0), -3.0f, 0.15f);
		EXPECT_NEAR(Curve(eqeight::HighCut48, 1000.0).At(1000.0), -3.0f, 0.15f);
	}

	TEST(EQEight, ScaleOnlyChangesGains) {
		Curve bell(eqeight::Bell, 1000.0, 10.0);
		bell.values[eqeight::Scale] = 50.0;
		EXPECT_NEAR(bell.At(1000.0), 5.0f, 0.05f);
		Curve cut(eqeight::LowCut48, 1000.0);
		const f32 before = cut.At(500.0);
		cut.values[eqeight::Scale] = 0.0;
		EXPECT_EQ(cut.At(500.0), before);
	}

	TEST(EQEight, AdaptQNarrowsLoudBells) {
		Curve bell(eqeight::Bell, 1000.0, 15.0);
		const f32 skirt = bell.At(2000.0);
		bell.values[eqeight::AdaptQ] = 1.0;
		EXPECT_NEAR(bell.At(1000.0), 15.0f, 0.05f);
		EXPECT_LT(bell.At(2000.0), skirt);
	}

	TEST(EQEight, OutputGainAppliesOnce) {
		Curve bell(eqeight::Bell, 1000.0, 6.0);
		bell.values[eqeight::OutputGain] = -6.0;
		EXPECT_NEAR(bell.At(20.0), -6.0f, 0.1f);
		EXPECT_NEAR(bell.At(1000.0, 0, 3), 6.0f, 0.05f);
	}

	TEST(EQEight, AudioMatchesDrawnCurve) {
		Curve curve(eqeight::Bell, 1200.0, 9.0, 1.5);
		curve.values[eqeight::BandParam(0, 0, eqeight::On)] = 1.0;
		curve.values[eqeight::BandParam(0, 0, eqeight::Frequency)] = 150.0;
		for (const bool oversample : {false, true}) {
			curve.values[eqeight::Oversample] = oversample ? 1.0 : 0.0;
			for (const f64 frequency : {60.0, 150.0, 700.0, 1200.0, 5000.0}) {
				Rig rig = curve.MakeRig();
				const Stereo out = rig.Run(MakeSine(48000, frequency, 0.1));
				EXPECT_NEAR(dsp::GainToDb(GetLevel(out.left, 24000) / 0.1), curve.At(frequency), 0.1) << frequency << oversample;
			}
		}
	}

	TEST(EQEight, OversamplingReportsLatency) {
		Curve curve(eqeight::Bell, 1000.0, 0.0);
		curve.values[eqeight::Oversample] = 1.0;
		Rig rig = curve.MakeRig();
		const u32 latency = rig.processor->GetLatency(*rig.device);
		EXPECT_EQ(latency, 15u);
		const Stereo in = MakeSine(4800, 1000.0, 0.5);
		const Stereo out = rig.Run(in);
		for (usize i = 200; i < 4800; ++i)
			ASSERT_NEAR(out.left[i], in.left[i - latency], 1e-3) << i;
	}

	TEST(EQEight, SplitModesFilterSeparately) {
		Curve curve(eqeight::Bell, 1000.0, -15.0, 0.71, 1);
		curve.values[eqeight::Mode] = eqeight::MidSide;
		const Stereo mono = MakeSine(48000, 1000.0, 0.5);
		EXPECT_NEAR(GetLevel(curve.MakeRig().Run(mono).left, 24000), 0.5, 0.005);
		Stereo sides = mono;
		for (f32& sample : sides.right)
			sample = -sample;
		EXPECT_NEAR(dsp::GainToDb(GetLevel(curve.MakeRig().Run(sides).left, 24000) / 0.5), -15.0, 0.3);
		curve.values[eqeight::Mode] = eqeight::LeftRight;
		const Stereo out = curve.MakeRig().Run(mono);
		EXPECT_NEAR(GetLevel(out.left, 24000), 0.5, 0.005);
		EXPECT_NEAR(dsp::GainToDb(GetLevel(out.right, 24000) / 0.5), -15.0, 0.3);
	}

	TEST(EQEight, BandSwitchDoesntClick) {
		Curve curve(eqeight::LowCut48, 2000.0);
		curve.Set(0, eqeight::On, 0.0);
		Rig rig = curve.MakeRig();
		const Stereo in = MakeSine(4800, 100.0, 0.5);
		rig.Run(in);
		const f64 allowed = 0.5 * dsp::kTau * 100.0 / 48000.0 * 2.0;
		rig.Set("On 4A", 1.0);
		const Stereo cut = rig.Run(in);
		EXPECT_LT(GetSteepest(cut.left), allowed);
		EXPECT_LT(GetLevel(cut.left, 2400), 0.001);
		rig.Set("Type 4A", eqeight::HighCut12);
		const Stereo open = rig.Run(in);
		EXPECT_LT(GetSteepest(open.left), allowed);
		EXPECT_NEAR(GetLevel(open.left, 2400), 0.5, 0.02);
		rig.Set("On 4A", 0.0);
		EXPECT_LT(GetSteepest(rig.Run(in).left), allowed);
	}

	TEST(EQEight, SplitBandSwitchDoesntClick) {
		for (const u32 mode : {eqeight::LeftRight, eqeight::MidSide}) {
			Curve curve(eqeight::LowCut48, 2000.0);
			curve.Set(1, eqeight::Type, eqeight::LowCut48);
			curve.Set(1, eqeight::Frequency, 2000.0);
			curve.Set(1, eqeight::On, 1.0);
			curve.values[eqeight::Mode] = mode;
			Rig rig = curve.MakeRig();
			Stereo in = MakeSine(4800, 100.0, 0.5);
			std::fill(in.right.begin(), in.right.end(), 0.0f);
			std::vector<f32> all = rig.Run(in).left;
			for (const auto& [id, value] : {std::pair("On 4A", 0.0), std::pair("On 4A", 1.0), std::pair("Type 4A", (f64)eqeight::HighCut12), std::pair("On 4B", 0.0)}) {
				rig.Set(id, value);
				const Stereo out = rig.Run(in);
				all.insert(all.end(), out.left.begin(), out.left.end());
			}
			EXPECT_LT(GetSteepest(all, 4800), 0.5 * dsp::kTau * 100.0 / 48000.0 * 2.0) << mode;
		}
	}

	TEST(EQEight, MovedBandReachesTarget) {
		Curve curve(eqeight::Bell, 1000.0, 12.0);
		Rig rig = curve.MakeRig();
		rig.Run(MakeSine(4800, 1000.0, 0.1));
		rig.Set("Gain 4A", -12.0);
		const Stereo out = rig.Run(MakeSine(48000, 1000.0, 0.1));
		EXPECT_NEAR(dsp::GainToDb(GetLevel(out.left, 24000) / 0.1), -12.0, 0.05);
	}

	TEST(EQEight, AuditionPlaysBand) {
		Rig rig = Curve(eqeight::Bell, 1000.0, 0.0, 4.0).MakeRig();
		static_cast<EQMonitor&>(*rig.processor->GetMonitor()).audition = 3;
		EXPECT_NEAR(GetLevel(rig.Run(MakeSine(24000, 1000.0, 0.5)).left, 12000), 0.5, 0.01);
		EXPECT_LT(GetLevel(rig.Run(MakeSine(24000, 100.0, 0.5)).left, 12000), 0.001);
	}

	TEST(EQEight, TapOnlyRunsWhenWatched) {
		Rig rig("EQEight");
		EQMonitor& monitor = static_cast<EQMonitor&>(*rig.processor->GetMonitor());
		rig.Run(MakeSine(kBlockFrames * 4, 440.0, 0.5));
		EXPECT_EQ(monitor.output.GetEnd(), 0u);
		monitor.Watch();
		rig.Run(MakeSine(kBlockFrames * 100, 440.0, 0.5));
		EXPECT_EQ(monitor.output.GetEnd(), kBlockFrames * 64u);
	}
}
