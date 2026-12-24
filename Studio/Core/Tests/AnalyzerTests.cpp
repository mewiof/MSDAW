#include "Devices/Analyzer.h"
#include "Rig.h"

#include "DSP/Spectrum.h"

namespace daw::test {
	namespace {
		class Meter {
		public:
			Meter() : rig("Analyzer"), readout(std::static_pointer_cast<AnalyzerMonitor>(rig.processor->GetMonitor())) {}

			void Run(const Stereo& signal) {
				rig.Run(signal);
				readout.RefreshLoudness();
				readout.RefreshCrest();
			}

			f32 GetSpectrumAt(f64 frequency, u32 trace = 0) const {
				const f64 position = std::log(frequency / analyzer::kMinFrequency) / std::log(analyzer::kMaxFrequency / analyzer::kMinFrequency);
				return readout.GetSpectrum(trace)[(usize)(position * AnalyzerReadout::kPoints)];
			}

			const AnalyzerReadout::Band& GetBandAt(f64 frequency) const {
				for (const AnalyzerReadout::Band& band : readout.GetBands()) {
					if (frequency < band.high)
						return band;
				}
				return readout.GetBands().back();
			}

			Rig rig;
			AnalyzerReadout readout;
		};

		Stereo MakeNoise(usize frames, f64 level, u32 seed) {
			dsp::Random random(seed);
			return MakeSignal(frames, [&](usize) { return (random.Next() * 2.0 - 1.0) * level; });
		}
	}

	TEST(Analyzer, LeavesAudioUntouched) {
		Meter meter;
		const Stereo in = MakeNoise(4800, 1.5, 7);
		EXPECT_EQ(meter.rig.Run(in).left, in.left);
	}

	TEST(Analyzer, ToneShowsAtFrequencyAndLevel) {
		Meter meter;
		meter.Run(MakeSine(16384, 1000.0, 0.5));
		meter.readout.RefreshSpectrum(analyzer::LeftRight, 0.0f, 0.02);
		const std::vector<f32>& spectrum = meter.readout.GetSpectrum(1);
		const usize loudest = (usize)(std::max_element(spectrum.begin(), spectrum.end()) - spectrum.begin());
		EXPECT_NEAR(dsp::spectrum::GetPointFrequency(loudest, spectrum.size(), analyzer::kMinFrequency, analyzer::kMaxFrequency), 1000.0, 50.0);
		EXPECT_NEAR(spectrum[loudest], -6.0f, 1.5f);
	}

	TEST(Analyzer, LowPointsUseSeparateBins) {
		Meter meter;
		meter.Run(MakeNoise(16384, 0.5, 3));
		meter.readout.RefreshSpectrum(analyzer::LeftRight, 0.0f, 0.02);
		const std::vector<f32>& spectrum = meter.readout.GetSpectrum(0);
		for (usize i = 21; i < 100; ++i)
			EXPECT_NE(spectrum[i], spectrum[i - 1]) << i;
	}

	TEST(Analyzer, TiltPivotsAtOneKilohertz) {
		Meter flat;
		Meter tilted;
		const Stereo noise = MakeNoise(16384, 0.3, 11);
		flat.Run(noise);
		tilted.Run(noise);
		flat.readout.RefreshSpectrum(analyzer::LeftRight, 0.0f, 0.02);
		tilted.readout.RefreshSpectrum(analyzer::LeftRight, 6.0f, 0.02);
		EXPECT_NEAR(tilted.GetSpectrumAt(1000.0) - flat.GetSpectrumAt(1000.0), 0.0f, 0.2f);
		EXPECT_NEAR(tilted.GetSpectrumAt(2000.0) - flat.GetSpectrumAt(2000.0), 6.0f, 0.2f);
	}

	TEST(Analyzer, SeparatesMidAndSide) {
		Meter meter;
		Stereo signal(16384);
		for (usize i = 0; i < signal.GetFrames(); ++i) {
			const f64 center = 0.5 * std::sin(dsp::kTau * 200.0 * i / 48000.0);
			const f64 sides = 0.5 * std::sin(dsp::kTau * 5000.0 * i / 48000.0);
			signal.left[i] = (f32)(center + sides);
			signal.right[i] = (f32)(center - sides);
		}
		meter.Run(signal);
		meter.readout.RefreshSpectrum(analyzer::MidSide, 0.0f, 0.02);
		EXPECT_GT(meter.GetSpectrumAt(200.0, 0), meter.GetSpectrumAt(200.0, 1) + 40.0f);
		EXPECT_GT(meter.GetSpectrumAt(5000.0, 1), meter.GetSpectrumAt(5000.0, 0) + 40.0f);
		EXPECT_NEAR(meter.GetBandAt(200.0).width, 0.0f, 0.01f);
		EXPECT_NEAR(meter.GetBandAt(5000.0).width, 1.0f, 0.01f);
		EXPECT_NEAR(meter.GetBandAt(5000.0).correlation, -1.0f, 0.01f);
	}

	TEST(Analyzer, CorrelationOfMonoInvertedAndUnrelated) {
		const Stereo first = MakeNoise(96000, 0.5, 1);
		Stereo inverted = first;
		for (f32& sample : inverted.right)
			sample = -sample;
		Stereo unrelated = first;
		unrelated.right = MakeNoise(96000, 0.5, 99).left;
		Meter meters[3];
		meters[0].Run(first);
		meters[1].Run(inverted);
		meters[2].Run(unrelated);
		EXPECT_NEAR(meters[0].readout.GetMonitor().correlation, 1.0f, 0.001f);
		EXPECT_NEAR(meters[1].readout.GetMonitor().correlation, -1.0f, 0.001f);
		EXPECT_NEAR(meters[2].readout.GetMonitor().correlation, 0.0f, 0.1f);
	}

	TEST(Analyzer, TruePeakBetweenSamples) {
		Meter meter;
		meter.Run(MakeSignal(8192, [](usize i) { return std::sin(dsp::kPi / 2.0 * i + dsp::kPi / 4.0); }));
		EXPECT_NEAR(meter.readout.GetMonitor().peak[0], 1.0f, 0.05f);
	}

	TEST(Analyzer, CrestFactorOfSineAndSquare) {
		Meter meters[2];
		meters[0].Run(MakeSine(32768, 220.0, 0.8));
		meters[1].Run(MakeSignal(32768, [](usize i) { return i / 100 % 2 == 0 ? 0.8 : -0.8; }));
		EXPECT_NEAR(meters[0].readout.GetCrestDb(), 3.01f, 0.1f);
		EXPECT_NEAR(meters[1].readout.GetCrestDb(), 0.0f, 0.1f);
	}

	TEST(Analyzer, LoudnessMatchesStandard) {
		Meter meter;
		meter.Run(MakeSine(48000 * 5, 997.0, 1.0));
		EXPECT_NEAR(meter.readout.GetIntegrated(), 0.0f, 0.05f);
		EXPECT_NEAR(meter.readout.GetMomentary(), 0.0f, 0.05f);
		EXPECT_NEAR(meter.readout.GetShortTerm(), 0.0f, 0.05f);
		Meter single;
		Stereo left = MakeSine(48000 * 5, 997.0, 1.0);
		std::fill(left.right.begin(), left.right.end(), 0.0f);
		single.Run(left);
		EXPECT_NEAR(single.readout.GetIntegrated(), -3.01f, 0.05f);
	}

	TEST(Analyzer, LoudnessAtOtherSampleRates) {
		for (const f64 rate : {44100.0, 96000.0}) {
			Rig rig("Analyzer", rate);
			AnalyzerReadout readout(std::static_pointer_cast<AnalyzerMonitor>(rig.processor->GetMonitor()));
			rig.Run(MakeSine((usize)rate * 4, 997.0, 0.1, rate));
			readout.RefreshLoudness();
			EXPECT_NEAR(readout.GetIntegrated(), -20.0f, 0.05f) << rate;
		}
	}

	TEST(Analyzer, IntegratedLoudnessGatesSilence) {
		Meter meter;
		meter.Run(MakeSine(48000 * 3, 997.0, 0.5));
		const f32 before = meter.readout.GetIntegrated();
		meter.Run(Stereo(48000 * 10));
		EXPECT_NEAR(meter.readout.GetIntegrated(), before, 0.5f);
		meter.readout.Clear();
		meter.Run(Stereo(4800));
		EXPECT_EQ(meter.readout.GetIntegrated(), dsp::kNoLoudness);
	}

	TEST(Analyzer, RangeSpansQuietAndLoudHalf) {
		Meter meter;
		meter.Run(MakeSine(48000 * 20, 997.0, 0.1));
		meter.Run(MakeSine(48000 * 20, 997.0, 0.4));
		EXPECT_NEAR(meter.readout.GetRange(), 12.04f, 0.2f);
	}

	TEST(Analyzer, ScopeStartsOnEdgeOrBeat) {
		Meter meter;
		meter.rig.play.playing = true;
		meter.Run(MakeSine(kBlockFrames * 150, 100.0, 0.5));
		std::vector<f32> left(2);
		std::vector<f32> right(2);
		const AnalyzerMonitor& monitor = meter.readout.GetMonitor();
		const u64 edge = meter.readout.FindScopeStart(analyzer::Edge, 960);
		monitor.tap.Read(left.data(), right.data(), 2, edge + 1);
		EXPECT_LE(left[0], 0.0f);
		EXPECT_GT(left[1], 0.0f);
		EXPECT_EQ(meter.readout.FindScopeStart(analyzer::Beat, 960), 24000u);
		EXPECT_EQ(meter.readout.FindScopeStart(analyzer::Free, 960), 38400u - 960u);
	}

	TEST(Analyzer, SpectrogramScrollsByTime) {
		Meter meter;
		meter.Run(MakeSine(16384, 1000.0, 0.5));
		for (u32 i = 0; i < 120; ++i)
			meter.readout.RefreshSpectrum(analyzer::Mono, 0.0f, 1.0 / 120.0);
		EXPECT_NEAR((f64)meter.readout.GetFirstColumn(), 40.0, 1.0);
	}
}
