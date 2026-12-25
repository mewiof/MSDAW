#include "SessionRig.h"

#include "Devices/DeviceParams.h"

namespace daw::test {
	namespace {
		ParamSpec MakeSpec(ParamUnit unit, f64 minimum, f64 maximum) {
			ParamSpec spec;
			spec.unit = unit;
			spec.minimum = minimum;
			spec.maximum = maximum;
			return spec;
		}
	}

	TEST(ParamText, HasNoNegativeZero) {
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Volume), -0.04), "+0.0 dB");
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Volume), -0.06), "-0.1 dB");
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Volume), -100.0), "-inf dB");
		EXPECT_EQ(params::Format(GetMixerSpec(MixerParam::Pan), -0.004), "0.00");
		EXPECT_EQ(params::Format(MakeSpec(ParamUnit::Percent, -100.0, 100.0), -0.4), "0%");
		EXPECT_EQ(params::Format(MakeSpec(ParamUnit::Degrees, -180.0, 180.0), -0.3), "0\u00b0");
	}

	TEST(ParamText, UnitChangesAfterRounding) {
		const ParamSpec hertz = MakeSpec(ParamUnit::Hertz, 0.0, 20000.0);
		EXPECT_EQ(params::Format(hertz, 9.99), "9.99 Hz");
		EXPECT_EQ(params::Format(hertz, 9.996), "10.0 Hz");
		EXPECT_EQ(params::Format(hertz, 999.94), "999.9 Hz");
		EXPECT_EQ(params::Format(hertz, 999.96), "1.00 kHz");
		const ParamSpec time = MakeSpec(ParamUnit::Milliseconds, 0.0, 10000.0);
		EXPECT_EQ(params::Format(time, 99.94), "99.9 ms");
		EXPECT_EQ(params::Format(time, 99.96), "100 ms");
	}

	TEST(ParamText, ReadsOnlyWholeValues) {
		const auto parse = [](const ParamSpec& spec, const char* text) {
			f64 value = 0.0;
			return params::Parse(spec, text, value) ? value : NAN;
		};
		const ParamSpec hertz = MakeSpec(ParamUnit::Hertz, 20.0, 20000.0);
		const ParamSpec time = MakeSpec(ParamUnit::Milliseconds, 0.0, 10000.0);
		const ParamSpec& tempo = GetMixerSpec(MixerParam::BPM);
		for (const char* text : {"nan", "info", "inf", "Nancy", ""})
			EXPECT_TRUE(std::isnan(parse(tempo, text))) << text;
		EXPECT_EQ(parse(tempo, "120 bpm"), 120.0);
		EXPECT_EQ(parse(tempo, "128,5"), 128.5);
		EXPECT_EQ(parse(time, "1.5 sec"), 1500.0);
		EXPECT_EQ(parse(time, "2 S"), 2000.0);
		for (const char* text : {"500us", "3 dB", "1 2"})
			EXPECT_TRUE(std::isnan(parse(time, text))) << text;
		EXPECT_EQ(parse(hertz, "440 hz"), 440.0);
		for (const char* text : {"1,000", "1,000.5", "12,500 Hz"})
			EXPECT_TRUE(std::isnan(parse(hertz, text))) << text;
		EXPECT_EQ(parse(time, "0,125"), 0.125);
	}

	TEST(ParamText, PluginsWithoutTextUsePercent) {
		SessionRig rig;
		const ParamRef cutoff = {rig.AddPlugin(rig.AddTrack(), VST2("Missing")), 3, "Cutoff"};
		rig.Settle();
		const Controls& controls = rig.session.GetControls();
		EXPECT_EQ(controls.Format(cutoff, 0.25), "25.0 %");
		EXPECT_DOUBLE_EQ(controls.Parse(cutoff, "25.0 %").value_or(-1.0), 0.25);
		EXPECT_DOUBLE_EQ(controls.Parse(cutoff, "25").value_or(-1.0), 0.25);
		EXPECT_DOUBLE_EQ(controls.Parse(cutoff, "200").value_or(-1.0), 1.0);
	}
}
