#include "Devices/AutoSidechain.h"
#include "Devices/DeviceParams.h"
#include "Devices/Limiter.h"
#include "Rig.h"

#include <random>

namespace daw::test {
	TEST(Effects, AudioDevicesHaveProcessors) {
		for (const DeviceType& type : GetDeviceTypes()) {
			const bool graph = type.id == "Rack" || type.id == "Modulator";
			EXPECT_EQ(MakeBuiltInProcessor(type.id) == nullptr, graph) << type.id;
		}
	}

	TEST(Effects, StableAtRangeLimits) {
		for (const DeviceType& type : GetDeviceTypes()) {
			if (!MakeBuiltInProcessor(type.id))
				continue;
			for (const bool high : {false, true}) {
				for (const f64 rate : {44100.0, 192000.0}) {
					Rig rig(type.id, rate);
					for (const ParamSpec& spec : type.params)
						rig.Set(spec.id, high ? spec.maximum : spec.minimum);
					const Stereo loud = rig.Run(MakeSine(20000, 200.0, 0.9, rate), std::vector<f32>(20000, 0.5f));
					for (const f32 sample : loud.left)
						ASSERT_TRUE(std::isfinite(sample)) << type.id << (high ? " high" : " low");
					rig.processor->Reset();
					const Stereo silent = rig.Run(Stereo(2000), std::vector<f32>(2000));
					EXPECT_LT(GetPeak(silent.left), 1e-6) << type.id << (high ? " high" : " low");
				}
			}
		}
	}

	TEST(Effects, TailsDecay) {
		std::mt19937 random(7);
		for (const DeviceType& type : GetDeviceTypes()) {
			if (!MakeBuiltInProcessor(type.id))
				continue;
			for (u32 round = 0; round < 8; ++round) {
				Rig rig(type.id);
				for (const ParamSpec& spec : type.params) {
					const f64 position = std::uniform_real_distribution<f64>(0.0, 1.0)(random);
					rig.Set(spec.id, params::Clamp(spec, params::FromPosition(spec, position)));
				}
				rig.Run(MakeSine(20000, 200.0, 0.9), std::vector<f32>(20000, 0.5f));
				const usize frames = 8 * 48000;
				const Stereo out = rig.Run(Stereo(frames), std::vector<f32>(frames));
				EXPECT_LT(GetPeak(out.left, frames - 4800), 1e-5) << type.id << " " << round;
			}
		}
	}

	TEST(Effects, ValueEventsAreFrameAccurate) {
		Rig rig("BitCrusher");
		rig.Set("Downsample", 1.0);
		Stereo signal = MakeSignal(kBlockFrames, [](usize i) { return i * 0.001; });
		const ParamEvent events[] = {{100, bitcrusher::Downsample, 40.0}, {200, bitcrusher::Downsample, 1.0}};
		ProcessContext context;
		context.left = signal.left.data();
		context.right = signal.right.data();
		context.frames = kBlockFrames;
		context.params = events;
		rig.processor->Process(context);
		EXPECT_NE(signal.left[98], signal.left[99]);
		EXPECT_EQ(signal.left[101], signal.left[120]);
		EXPECT_NE(signal.left[210], signal.left[211]);
	}

	TEST(BitCrusher, LowBitDepthQuantizes) {
		Rig rig("BitCrusher");
		rig.Set("Bits", 3.0);
		const Stereo out = rig.Run(MakeSine(4800, 100.0, 0.99));
		std::vector<f32> levels = out.left;
		std::sort(levels.begin(), levels.end());
		levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
		EXPECT_EQ(levels.size(), 8u);
	}

	TEST(BitCrusher, WholeDepthsMatchLegacyOutput) {
		const auto old = [](f64 input, f64 bits) { return std::floor((input + 1.0) * 0.5 * std::exp2(bits)) / std::exp2(bits) * 2.0 - 1.0; };
		for (const f64 bits : {1.0, 4.0, 8.0, 12.0}) {
			Rig rig("BitCrusher");
			rig.Set("Bits", bits);
			const Stereo in = MakeSine(4800, 101.0, 0.9);
			const Stereo out = rig.Run(in);
			for (usize i = 0; i < 4800; ++i)
				ASSERT_NEAR(out.left[i], old(in.left[i], bits), 1e-7) << bits;
		}
		Rig rig("BitCrusher");
		rig.Set("Bits", 5.3);
		EXPECT_EQ(GetPeak(rig.Run(Stereo(1000)).left), 0.0);
	}

	TEST(BitCrusher, DefaultsDontChangeSamples) {
		Rig rig("BitCrusher");
		const Stereo in = MakeSine(4800, 100.0, 0.9);
		const Stereo out = rig.Run(in);
		for (usize i = 0; i < 4800; ++i)
			ASSERT_NEAR(out.left[i], in.left[i], 1e-6);
	}

	TEST(Limiter, StaysBelowCeiling) {
		Rig rig("Limiter");
		rig.Set("Gain", 12.0);
		rig.Set("Ceiling", -3.0);
		Stereo signal = MakeSine(48000, 110.0, 0.5);
		std::fill_n(signal.left.begin(), 2000, 0.0f);
		std::fill_n(signal.right.begin(), 2000, 0.0f);
		signal.left[20000] = 1.0f;
		const Stereo out = rig.Run(signal);
		const f64 ceiling = dsp::DbToGain(-3.0);
		EXPECT_LE(GetPeak(out.left), ceiling + 1e-6);
		EXPECT_GT(GetPeak(out.left), ceiling * 0.95);
	}

	TEST(Limiter, ReportsGainReduction) {
		Rig rig("Limiter");
		LimiterMonitor& monitor = static_cast<LimiterMonitor&>(*rig.processor->GetMonitor());
		rig.Run(MakeSine(4800, 440.0, 0.5));
		EXPECT_EQ(monitor.TakeGain(), 1.0f);
		rig.Run(MakeSine(4800, 440.0, 2.0));
		rig.Run(MakeSine(4800, 440.0, 0.1));
		EXPECT_NEAR(monitor.TakeGain(), 0.5f, 0.01f);
	}

	TEST(Limiter, QuietSignalIsOnlyDelayed) {
		Rig rig("Limiter");
		rig.Set("Lookahead", 1.0);
		const u32 latency = rig.processor->GetLatency(*rig.device);
		EXPECT_EQ(latency, 48u);
		const Stereo in = MakeSine(4800, 440.0, 0.25);
		const Stereo out = rig.Run(in);
		for (usize i = latency; i < 4800; ++i)
			ASSERT_NEAR(out.left[i], in.left[i - latency], 1e-6) << i;
	}

	TEST(Limiter, LookaheadCatchesTransients) {
		Rig rig("Limiter");
		rig.Set("Lookahead", 2.0);
		const Stereo in = MakeSignal(9600, [](usize i) { return i < 4800 ? 0.1 : 2.0 * std::sin((i - 4800) * 0.3); });
		const Stereo out = rig.Run(in);
		const u32 latency = rig.processor->GetLatency(*rig.device);
		const f64 gain = out.left[4801 + latency] / in.left[4801];
		EXPECT_LT(gain, 0.75);
		for (usize i = 4801; i < 4806; ++i)
			EXPECT_NEAR(out.left[i + latency] / in.left[i], gain, 0.02) << i;
	}

	TEST(Limiter, AutomatedLookaheadDoesntShiftAudio) {
		Rig rig("Limiter");
		rig.Set("Lookahead", 2.0);
		const Stereo in = MakeSine(9600, 440.0, 0.25);
		Stereo out = in;
		for (usize at = 0; at + kBlockFrames <= in.GetFrames(); at += kBlockFrames) {
			const ParamEvent event = {0, limiter::Lookahead, at % 512 == 0 ? 0.5 : 9.0};
			ProcessContext context;
			context.left = out.left.data() + at;
			context.right = out.right.data() + at;
			context.frames = kBlockFrames;
			context.params = {&event, 1};
			context.latency = 96;
			rig.processor->Process(context);
		}
		for (usize i = 96; i < 9000; ++i)
			ASSERT_NEAR(out.left[i], in.left[i - 96], 1e-6) << i;
	}

	static std::vector<f32> MakeKicks(usize frames, usize every, usize length) {
		std::vector<f32> kicks(frames);
		for (usize i = 0; i < frames; ++i)
			kicks[i] = i % every < length ? 0.8f * (f32)std::sin((f64)(i % every) * 0.05) : 0.0f;
		return kicks;
	}

	static Stereo MakeSteady(usize frames) {
		return MakeSignal(frames, [](usize) { return 1.0; });
	}

	TEST(AutoSidechain, HitsDuckEqually) {
		Rig rig("AutoSidechain");
		rig.Set("Depth", -12.0);
		std::vector<f32> kicks = MakeKicks(48000, 24000, 3000);
		for (usize i = 24000; i < 48000; ++i)
			kicks[i] = i < 24500 ? kicks[i] * 1.2f : 0.0f;
		const Stereo out = rig.Run(MakeSteady(48000), kicks);
		EXPECT_NEAR(*std::min_element(out.left.begin(), out.left.begin() + 24000), dsp::DbToGain(-12.0), 0.001);
		EXPECT_NEAR(*std::min_element(out.left.begin() + 24000, out.left.end()), dsp::DbToGain(-12.0), 0.001);
		EXPECT_NEAR(out.left[23999], 1.0f, 1e-6);
		EXPECT_NEAR(out.left[4000], out.left[28000], 0.01f);
	}

	TEST(AutoSidechain, EarlyHitsDontJump) {
		for (const u32 mode : {autosidechain::Duck, autosidechain::Free}) {
			for (const f64 attack : {5.0, 150.0}) {
				Rig rig("AutoSidechain");
				rig.Set("Mode", mode);
				rig.Set("Rate", 5);
				rig.Set("Depth", -18.0);
				rig.Set("Attack", attack);
				rig.Set("Release", 600.0);
				rig.Set("Curve", -0.5);
				rig.play.playing = true;
				const Stereo out = rig.Run(MakeSteady(48000), MakeKicks(48000, 6000, 1500));
				EXPECT_LT(*std::min_element(out.left.begin(), out.left.end()), dsp::DbToGain(-15.0)) << mode;
				EXPECT_LT(GetSteepest(out.left, 1000), 0.02) << mode << ", attack " << attack;
			}
		}
	}

	TEST(AutoSidechain, OnlyFreeModeWorksWithoutSource) {
		Rig rig("AutoSidechain");
		EXPECT_EQ(GetPeak(rig.Run(MakeSteady(4800)).left), 1.0);
		rig.Set("Mode", autosidechain::Free);
		rig.Set("Rate", 2);
		rig.Set("Depth", -24.0);
		rig.Set("Attack", 0.1);
		rig.play.playing = true;
		const Stereo out = rig.Run(MakeSteady(48000));
		for (const usize beat : {0, 24000}) {
			EXPECT_NEAR(out.left[beat + 500], dsp::DbToGain(-24.0), 0.001) << beat;
			EXPECT_EQ(out.left[beat + 20000], 1.0f) << beat;
		}
	}

	TEST(AutoSidechain, FollowCompressesByRatio) {
		Rig rig("AutoSidechain");
		rig.Set("Mode", autosidechain::Follow);
		rig.Set("Thresh", -20.0);
		rig.Set("Ratio", 4.0);
		rig.Set("Knee", 0.0);
		rig.Set("Det HP", 20.0);
		rig.Set("Det LP", 20000.0);
		std::vector<f32> source(48000);
		for (usize i = 0; i < source.size(); ++i)
			source[i] = i / 12 % 2 == 0 ? 0.5f : -0.5f;
		const Stereo out = rig.Run(MakeSteady(48000), source);
		EXPECT_NEAR(dsp::GainToDb(out.left.back()), -10.5, 0.5);
		rig.Set("Amount", 50.0);
		EXPECT_NEAR(dsp::GainToDb(rig.Run(MakeSteady(48000), source).left.back()), -5.25, 0.3);
	}

	TEST(AutoSidechain, ListenPlaysDetector) {
		Rig rig("AutoSidechain");
		static_cast<SidechainMonitor&>(*rig.processor->GetMonitor()).listen = true;
		std::vector<f32> source(4800);
		for (usize i = 0; i < source.size(); ++i)
			source[i] = (f32)std::sin((f64)i * 0.1);
		const Stereo out = rig.Run(MakeSteady(4800), source);
		EXPECT_NEAR(GetLevel(out.left, 1000), 1.0, 0.1);
		EXPECT_LT(*std::min_element(out.left.begin(), out.left.end()), -0.8f);
	}

	TEST(AutoSidechain, EnvelopeHasAttackHoldRelease) {
		std::vector<f64> values = MakeDevice("AutoSidechain")->values;
		values[autosidechain::Attack] = 10.0;
		values[autosidechain::Hold] = 20.0;
		values[autosidechain::Release] = 100.0;
		values[autosidechain::Curve] = 0.0;
		EXPECT_NEAR(autosidechain::GetEnvelopeSeconds(values), 0.13, 1e-9);
		EXPECT_NEAR(autosidechain::GetEnvelope(values, 0.005), 0.5f, 1e-5);
		EXPECT_EQ(autosidechain::GetEnvelope(values, 0.02), 1.0f);
		EXPECT_NEAR(autosidechain::GetEnvelope(values, 0.08), 0.5f, 1e-5);
		EXPECT_EQ(autosidechain::GetEnvelope(values, 0.2), 0.0f);
	}
}
