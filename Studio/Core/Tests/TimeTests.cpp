#include "Build.h"
#include "Devices/DeviceParams.h"
#include "Model/Param.h"
#include "Time/Grid.h"
#include "Time/TempoMap.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace daw::test {
	TEST(Curve, ConstantOutsideAndLinearInside) {
		const std::vector<CurvePoint> points = {MakePoint(1.0, 10.0), MakePoint(3.0, 20.0)};
		EXPECT_EQ(curves::Evaluate(points, 0.0), 10.0);
		EXPECT_EQ(curves::Evaluate(points, 1.0), 10.0);
		EXPECT_DOUBLE_EQ(curves::Evaluate(points, 2.0), 15.0);
		EXPECT_EQ(curves::Evaluate(points, 3.0), 20.0);
		EXPECT_EQ(curves::Evaluate(points, 99.0), 20.0);
	}

	TEST(Curve, TensionBendsBothWays) {
		for (const f32 tension : {-1.5f, -0.99f, -0.4f, 0.0f, 0.4f, 0.99f, 1.5f}) {
			EXPECT_NEAR(curves::Shape(0.0, tension), 0.0, 1e-12);
			EXPECT_NEAR(curves::Shape(1.0, tension), 1.0, 1e-12);
		}
		EXPECT_GT(curves::Shape(0.5, 0.5f), 0.5);
		EXPECT_LT(curves::Shape(0.5, -0.5f), 0.5);
		EXPECT_NEAR(curves::Shape(0.3, 0.6f), 1.0 - curves::Shape(0.7, -0.6f), 1e-12);
	}

	TEST(Curve, TwoPointsOnBeatMakeStep) {
		const std::vector<CurvePoint> points = {MakePoint(0.0, 1.0), MakePoint(2.0, 1.0), MakePoint(2.0, 5.0), MakePoint(4.0, 5.0)};
		EXPECT_DOUBLE_EQ(curves::Evaluate(points, 1.999), 1.0);
		EXPECT_DOUBLE_EQ(curves::Evaluate(points, 2.0), 5.0);
	}

	TEST(TempoMap, ConstantTempo) {
		const TempoMap tempo(150.0);
		EXPECT_DOUBLE_EQ(tempo.GetSeconds(10.0), 4.0);
		EXPECT_DOUBLE_EQ(tempo.GetBeat(4.0), 10.0);
		EXPECT_EQ(tempo.GetFrame(1.0, 48000.0), 19200);
		EXPECT_DOUBLE_EQ(tempo.GetSeconds(-1.0), -0.4);
		EXPECT_TRUE(tempo.IsConstant());
	}

	TEST(TempoMap, RampMatchesNumericIntegral) {
		const TempoMap tempo(120.0, {MakePoint(4.0, 80.0), MakePoint(12.0, 160.0, 0.5f), MakePoint(20.0, 100.0)});
		const std::vector<CurvePoint> points = {MakePoint(4.0, 80.0), MakePoint(12.0, 160.0, 0.5f), MakePoint(20.0, 100.0)};
		f64 seconds = 0.0;
		constexpr f64 kStep = 1e-4;
		for (f64 beat = 0.0; beat < 24.0; beat += kStep)
			seconds += 60.0 / curves::Evaluate(points, beat + kStep * 0.5) * kStep;
		EXPECT_NEAR(tempo.GetSeconds(24.0), seconds, 2e-3);
		EXPECT_DOUBLE_EQ(tempo.GetBPM(0.0), 80.0);
		EXPECT_NEAR(tempo.GetBPM(8.0), 120.0, 1e-9);
		EXPECT_DOUBLE_EQ(tempo.GetBPM(30.0), 100.0);
	}

	TEST(TempoMap, BeatsAndSecondsAreInverse) {
		std::mt19937 random(3);
		std::uniform_real_distribution<f64> unit(0.0, 1.0);
		for (u32 round = 0; round < 50; ++round) {
			std::vector<CurvePoint> points;
			f64 beat = 0.0;
			for (u32 i = 0; i < 6; ++i) {
				points.push_back(MakePoint(beat, 20.0 + unit(random) * 280.0, (f32)(unit(random) * 2.0 - 1.0)));
				beat += unit(random) < 0.2 ? 0.0 : unit(random) * 16.0;
			}
			const TempoMap tempo(120.0, points);
			f64 previous = -1.0;
			for (f64 at = 0.0; at < beat + 8.0; at += 0.37) {
				const f64 seconds = tempo.GetSeconds(at);
				ASSERT_GT(seconds, previous);
				ASSERT_NEAR(tempo.GetBeat(seconds), at, 1e-7);
				previous = seconds;
			}
		}
	}

	TEST(TempoMap, StepChangesTempoImmediately) {
		const TempoMap tempo(120.0, {MakePoint(0.0, 120.0), MakePoint(4.0, 120.0), MakePoint(4.0, 60.0)});
		EXPECT_NEAR(tempo.GetSeconds(4.0), 2.0, 1e-12);
		EXPECT_NEAR(tempo.GetSeconds(6.0), 4.0, 1e-12);
	}

	TEST(TempoMap, ProjectTempoIsOnMaster) {
		Song song;
		song.Apply([&](Draft& draft) { edits::SetParam(draft, {draft.Get().master->id, (ParamKey)MixerParam::BPM, ""}, 90.0); });
		EXPECT_DOUBLE_EQ(song.GetTempo().GetBPM(0.0), 90.0);
	}

	TEST(Grid, AdaptiveStepFollowsZoom) {
		f64 previous = 100.0;
		for (f64 zoom = 0.5; zoom < 5000.0; zoom *= 1.35) {
			const f64 step = grid::AdaptiveStep(zoom);
			EXPECT_NEAR(std::log2(step), std::round(std::log2(step)), 1e-9);
			EXPECT_LE(step, previous);
			if (step < 16.0) {
				EXPECT_GE(step * zoom, grid::kMinCellPixels);
			}
			previous = step;
		}
		EXPECT_EQ(grid::AdaptiveStep(100.0, {}, 40.0), 0.5);
	}

	TEST(Grid, AdaptiveStepFitsBar) {
		const TimeSignature waltz = {3, 4};
		EXPECT_EQ(grid::AdaptiveStep(18.0, waltz), 1.0);
		EXPECT_EQ(grid::AdaptiveStep(17.0, waltz), 3.0);
		EXPECT_EQ(grid::AdaptiveStep(5.0, waltz), 6.0);
		EXPECT_EQ(grid::AdaptiveStep(0.1, waltz), 12.0);
		EXPECT_EQ(grid::AdaptiveStep(20.0, {7, 8}), 3.5);
		EXPECT_EQ(grid::AdaptiveStep(40.0, {7, 8}), 0.5);
		EXPECT_EQ(grid::GetMark(6.0, waltz), grid::Mark::Bar);
		EXPECT_EQ(grid::GetMark(4.0, waltz), grid::Mark::Beat);
		EXPECT_EQ(grid::GetMark(0.5, waltz), grid::Mark::Part);
		EXPECT_EQ(grid::GetMark(0.5, {7, 8}), grid::Mark::Beat);
	}

	TEST(Grid, FixedDivisionOfWholeNote) {
		EXPECT_DOUBLE_EQ(grid::Step({1, 16, false}, 60.0), 0.25);
		EXPECT_DOUBLE_EQ(grid::Step({3, 8, false}, 60.0), 1.5);
		EXPECT_DOUBLE_EQ(grid::Step({1, 16, true}, 40.0), grid::AdaptiveStep(40.0));
	}

	TEST(Grid, CellOfWholeNote) {
		using Fraction = std::pair<u32, u32>;
		EXPECT_EQ(grid::GetFraction({2, 8, false}, 60.0), Fraction(2, 8));
		EXPECT_EQ(grid::GetFraction({1, 3, false}, 60.0), Fraction(1, 3));
		EXPECT_EQ(grid::GetFraction({1, 4, true}, 20.0), Fraction(1, 4));
		EXPECT_EQ(grid::GetFraction({1, 4, true}, 80.0), Fraction(1, 16));
		EXPECT_EQ(grid::GetFraction({1, 4, true}, 5000.0), Fraction(1, 256));
		EXPECT_EQ(grid::GetFraction({1, 4, true}, 5.0), Fraction(1, 1));
		EXPECT_EQ(grid::GetFraction({1, 4, true}, 2.0), Fraction(4, 1));
		EXPECT_EQ(grid::GetFraction({1, 4, true}, 5.0, {6, 8}), Fraction(3, 2));
	}

	TEST(Grid, SnapStopsAtZero) {
		EXPECT_DOUBLE_EQ(grid::Snap(1.13, 0.25), 1.25);
		EXPECT_DOUBLE_EQ(grid::Snap(-3.0, 0.25), 0.0);
		EXPECT_DOUBLE_EQ(grid::SnapDown(1.24, 0.25), 1.0);
		EXPECT_DOUBLE_EQ(grid::SnapDown(0.1 * 3.0, 0.1), 0.1 * 3.0);
	}

	TEST(Grid, PositionsUseTimeSignature) {
		EXPECT_EQ(grid::FormatPosition(0.0, {4, 4}), "1.1.1");
		EXPECT_EQ(grid::FormatPosition(5.5, {4, 4}), "2.2.3");
		EXPECT_EQ(grid::FormatPosition(3.0, {3, 4}), "2.1.1");
		EXPECT_EQ(grid::FormatPosition(3.5, {6, 8}), "2.2.1");
		EXPECT_EQ(grid::FormatTime(61.2345), "1:01.234");
	}

	TEST(Param, PositionAndValueAreInverse) {
		for (const DeviceType& type : GetDeviceTypes()) {
			for (const ParamSpec& spec : type.params) {
				EXPECT_GE(spec.initial, spec.minimum) << type.id << " " << spec.id;
				EXPECT_LE(spec.initial, spec.maximum) << type.id << " " << spec.id;
				for (const f64 position : {0.0, 0.25, 0.5, 1.0}) {
					const f64 value = params::FromPosition(spec, position);
					if (!spec.IsStepped()) {
						EXPECT_NEAR(params::ToPosition(spec, value), position, 1e-4) << type.id << " " << spec.id;
					}
				}
			}
		}
	}

	TEST(Param, DragsLandOnRoundValues) {
		const ParamSpec& volume = GetMixerSpec(MixerParam::Volume);
		const f64 zero = params::ToPosition(volume, 0.0);
		EXPECT_EQ(params::FromPosition(volume, zero - 1.7e-7), 0.0);
		EXPECT_FALSE(std::signbit(params::FromPosition(volume, zero - 1.7e-7)));
		EXPECT_EQ(params::FromPosition(volume, params::ToPosition(volume, -3.3)), -3.3);
		EXPECT_EQ(params::FromPosition(volume, 0.0), -60.0);
		EXPECT_EQ(params::FromPosition(volume, 1.0), 6.0);
		ParamSpec frequency;
		frequency.minimum = 20.0;
		frequency.maximum = 20000.0;
		frequency.logarithmic = true;
		EXPECT_EQ(params::FromPosition(frequency, 0.5), 632.46);
	}

	TEST(Param, FormattedValuesParse) {
		for (const DeviceType& type : GetDeviceTypes()) {
			for (const ParamSpec& spec : type.params) {
				const f64 value = params::FromPosition(spec, 0.6);
				f64 back = 0.0;
				ASSERT_TRUE(params::Parse(spec, params::Format(spec, value), back)) << type.id << " " << spec.id << " " << params::Format(spec, value);
				EXPECT_NEAR(back, value, std::max(std::abs(value) * 0.02, 0.6)) << type.id << " " << spec.id;
			}
		}
	}

	TEST(Param, ParsesTypedUnits) {
		const ParamSpec& frequency = *FindParam(*FindDeviceType("Phaser"), "Frequency");
		f64 value = 0.0;
		EXPECT_TRUE(params::Parse(frequency, "2k", value));
		EXPECT_DOUBLE_EQ(value, 2000.0);
		EXPECT_TRUE(params::Parse(frequency, "1,5 kHz", value));
		EXPECT_DOUBLE_EQ(value, 1500.0);
		EXPECT_TRUE(params::Parse(frequency, "1", value));
		EXPECT_DOUBLE_EQ(value, frequency.minimum);
		EXPECT_FALSE(params::Parse(frequency, "loud", value));
		const ParamSpec& shape = *FindParam(*FindDeviceType("Phaser"), "LFO Shape");
		EXPECT_TRUE(params::Parse(shape, "saw", value));
		EXPECT_DOUBLE_EQ(value, phaser::Saw);
	}

	TEST(Param, NamesAreUniquePerDevice) {
		for (const DeviceType& type : GetDeviceTypes()) {
			for (usize i = 0; i < type.params.size(); ++i) {
				EXPECT_EQ(type.params[i].key, i);
				EXPECT_EQ(FindParam(type, type.params[i].id), &type.params[i]);
			}
		}
	}
}
