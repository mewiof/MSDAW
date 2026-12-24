#include "Devices/Phaser.h"
#include "Rig.h"

namespace daw::test {
	static std::vector<f64> MakeStill() {
		std::vector<f64> values = MakeDevice("Phaser")->values;
		values[phaser::LFOAmount] = 0.0;
		values[phaser::EnvelopeAmount] = 0.0;
		values[phaser::Feedback] = 0.0;
		values[phaser::DryWet] = 100.0;
		return values;
	}

	static std::vector<f64> MakeAxis(usize count) {
		std::vector<f64> axis(count);
		for (usize i = 0; i < count; ++i)
			axis[i] = 30.0 * std::pow(20000.0 / 30.0, (f64)i / (count - 1));
		return axis;
	}

	static std::vector<f64> FindNotches(const std::vector<f64>& values, f32 below = -20.0f) {
		const std::vector<f64> axis = MakeAxis(4000);
		std::vector<f32> response(axis.size());
		phaser::GetResponseDb(values, 48000.0, axis, response);
		std::vector<f64> notches;
		for (usize i = 1; i + 1 < axis.size(); ++i) {
			if (response[i] < below && response[i] <= response[i - 1] && response[i] < response[i + 1])
				notches.push_back(axis[i]);
		}
		return notches;
	}

	static Rig MakeRig(const std::vector<f64>& values) {
		Rig rig("Phaser");
		rig.device->values = values;
		for (ParamKey key = 0; key < values.size(); ++key)
			rig.processor->SetValue(key, values[key]);
		return rig;
	}

	TEST(Phaser, OneNotchPerPole) {
		std::vector<f64> values = MakeStill();
		values[phaser::Frequency] = 700.0;
		for (u32 poles = 1; poles <= 6; ++poles) {
			values[phaser::Poles] = poles;
			EXPECT_EQ(FindNotches(values).size(), poles);
		}
	}

	TEST(Phaser, EarthStacksAndSpaceSpreadsSections) {
		std::vector<f64> values = MakeStill();
		values[phaser::Poles] = 4.0;
		std::array<f64, phaser::kMaxPoles> sections;
		ASSERT_EQ(phaser::GetSectionFrequencies(values, 500.0, 48000.0, sections), 4u);
		EXPECT_EQ(sections[3], 500.0);
		values[phaser::Spacing] = phaser::Space;
		phaser::GetSectionFrequencies(values, 500.0, 48000.0, sections);
		EXPECT_EQ(sections[3], 2000.0);
	}

	TEST(Phaser, FeedbackMatchesReferenceLevels) {
		std::vector<f64> values = MakeStill();
		values[phaser::Feedback] = 0.99;
		const std::vector<f64> axis = MakeAxis(8000);
		std::vector<f32> response(axis.size());
		phaser::GetResponseDb(values, 48000.0, axis, response);
		EXPECT_NEAR(*std::max_element(response.begin(), response.end()), 4.5f, 0.6f);
		EXPECT_NEAR(*std::min_element(response.begin(), response.end()), -14.8f, 1.0f);
	}

	TEST(Phaser, NotchesFollowFrequency) {
		std::vector<f64> values = MakeStill();
		values[phaser::Frequency] = 400.0;
		const std::vector<f64> low = FindNotches(values);
		values[phaser::Frequency] = 3200.0;
		const std::vector<f64> high = FindNotches(values);
		ASSERT_EQ(low.size(), high.size());
		for (usize i = 0; i < low.size(); ++i)
			EXPECT_NEAR(high[i] / low[i], 8.0, 0.6);
	}

	TEST(Phaser, AudioMatchesDrawnResponse) {
		std::vector<f64> values = MakeStill();
		values[phaser::Feedback] = 0.8;
		values[phaser::DryWet] = 70.0;
		for (const f64 frequency : {120.0, 700.0, 1050.0, 1700.0, 6000.0, 12000.0}) {
			f32 drawn = 0.0f;
			phaser::GetResponseDb(values, 48000.0, {&frequency, 1}, {&drawn, 1});
			Rig rig = MakeRig(values);
			const Stereo out = rig.Run(MakeSine(48000, frequency, 0.5));
			EXPECT_NEAR(dsp::GainToDb(GetLevel(out.left, 24000) / 0.5), drawn, 0.15) << frequency;
		}
	}

	TEST(Phaser, DryDoesntChangeSamples) {
		std::vector<f64> values = MakeDevice("Phaser")->values;
		values[phaser::DryWet] = 0.0;
		Rig rig = MakeRig(values);
		const Stereo in = MakeSine(2048, 220.0, 0.5);
		EXPECT_EQ(rig.Run(in).left, in.left);
	}

	TEST(Phaser, SyncedLFOFollowsSong) {
		std::vector<f64> values = MakeDevice("Phaser")->values;
		values[phaser::LFOSync] = 1.0;
		values[phaser::LFOAmount] = 100.0;
		values[phaser::LFOPhase] = 0.0;
		Rig rig = MakeRig(values);
		rig.play.playing = true;
		rig.play.beat = 7.25;
		rig.Run(Stereo(1));
		const PhaserMonitor& monitor = static_cast<const PhaserMonitor&>(*rig.processor->GetMonitor());
		EXPECT_NEAR(monitor.frequency[0], 1050.0 * std::exp2(0.89), 1.0);
		EXPECT_EQ(monitor.frequency[0], monitor.frequency[1]);
	}

	TEST(Phaser, PhaseOffsetsChannels) {
		std::vector<f64> values = MakeDevice("Phaser")->values;
		values[phaser::LFOAmount] = 100.0;
		values[phaser::LFOPhase] = 180.0;
		values[phaser::LFORate] = 1.0;
		Rig rig = MakeRig(values);
		rig.Run(Stereo(12000));
		const PhaserMonitor& monitor = static_cast<const PhaserMonitor&>(*rig.processor->GetMonitor());
		EXPECT_NEAR(monitor.frequency[0] * monitor.frequency[1], 1050.0 * 1050.0, 5000.0);
		EXPECT_GT(monitor.frequency[0], monitor.frequency[1] * 3.0f);
	}

	TEST(Phaser, EnvelopeFollowsInput) {
		std::vector<f64> values = MakeStill();
		values[phaser::EnvelopeAmount] = 50.0;
		Rig rig = MakeRig(values);
		rig.Run(MakeSine(24000, 1000.0, 1.0));
		const PhaserMonitor& monitor = static_cast<const PhaserMonitor&>(*rig.processor->GetMonitor());
		EXPECT_GT(monitor.frequency[0], 1800.0f);
		rig.Run(Stereo(96000));
		EXPECT_NEAR(monitor.frequency[0], 1050.0f, 5.0f);
	}
}
