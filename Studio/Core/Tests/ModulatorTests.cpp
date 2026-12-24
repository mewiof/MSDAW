#include "Devices/DeviceTypes.h"
#include "Devices/Modulator.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace daw::test {
	namespace {
		struct Driver {
			Driver() { moment.playing = true; }

			f64 At(f64 beat) {
				moment.seconds = std::max(beat - moment.beat, 0.0) * 0.5;
				moment.beat = beat;
				const f64 value = voice.Evaluate(device->values, *device->GetModulator(), moment);
				moment.jumped = false;
				moment.note = false;
				return value;
			}
			f64 To(f64 beat) {
				f64 value = 0.0;
				for (f64 at = moment.beat + 0.01; at < beat; at += 0.01)
					value = At(at);
				return beat > moment.beat ? At(beat) : value;
			}
			f64& operator[](ParamKey key) { return device->values[key]; }

			std::shared_ptr<Device> device = std::make_shared<Device>(*MakeDevice("Modulator"));
			ModulatorVoice voice;
			ModulatorVoice::Moment moment;
		};
	}

	TEST(Modulator, SyncedCycleFollowsSong) {
		Driver driver;
		driver[modulator::ShapeA] = modulator::SawUp;
		driver[modulator::Division] = 3;
		EXPECT_NEAR(driver.At(0.0), 0.0, 1e-9);
		EXPECT_NEAR(driver.At(1.0), 0.25, 1e-9);
		EXPECT_NEAR(driver.At(3.0), 0.75, 1e-9);
		EXPECT_NEAR(driver.At(5.0), 0.25, 1e-9);
		driver.moment.jumped = true;
		EXPECT_NEAR(driver.At(9.0), 0.0, 1e-9);
		driver[modulator::Restart] = 0.0;
		driver.moment.jumped = true;
		EXPECT_NEAR(driver.At(9.0), 0.25, 1e-9);
	}

	TEST(Modulator, FreeRateRunsWhileStopped) {
		Driver driver;
		driver[modulator::ShapeA] = modulator::SawUp;
		driver[modulator::Sync] = 0.0;
		driver[modulator::Rate] = 0.5;
		driver.At(0.0);
		EXPECT_NEAR(driver.To(1.0), 0.25, 1e-6);
		driver.moment.playing = false;
		EXPECT_NEAR(driver.To(2.0), 0.5, 1e-6);
	}

	TEST(Modulator, StopContinuesPhase) {
		Driver driver;
		driver[modulator::ShapeA] = modulator::SawUp;
		driver[modulator::Division] = 3;
		driver.At(0.0);
		driver.At(2.0);
		driver.moment.playing = false;
		EXPECT_NEAR(driver.At(3.0), 0.75, 1e-9);
	}

	TEST(Modulator, NotesRestartCycle) {
		Driver driver;
		driver[modulator::ShapeA] = modulator::SawUp;
		driver[modulator::Division] = 3;
		driver.At(0.0);
		driver.At(1.0);
		driver.moment.note = true;
		driver.moment.noteBeat = 1.4;
		EXPECT_NEAR(driver.At(1.5), 0.025, 1e-9);
		driver[modulator::Restart] = 0.0;
		driver.moment.note = true;
		driver.moment.noteBeat = 2.0;
		EXPECT_NEAR(driver.At(2.0), 0.5, 1e-9);
	}

	TEST(Modulator, StepperAndPerformerSteps) {
		Driver driver;
		driver[modulator::Division] = 3;
		driver[modulator::Steps] = 4;
		driver[modulator::Mode] = modulator::Stepper;
		Modulator& pattern = *driver.device->GetModulator();
		pattern.lanes[0].levels = {0.1f, 0.9f, 0.4f, 0.6f};
		EXPECT_NEAR(driver.At(0.0), 0.1, 1e-6);
		EXPECT_NEAR(driver.At(0.99), 0.1, 1e-6);
		EXPECT_NEAR(driver.At(1.5), 0.9, 1e-6);
		EXPECT_NEAR(driver.At(3.0), 0.6, 1e-6);
		driver[modulator::Mode] = modulator::Performer;
		pattern.lanes[0].curves = {modulator::RampUp, modulator::RampUp, modulator::Silent, modulator::Hold};
		pattern.lanes[0].heights = {1.0f, 0.5f, 1.0f, 0.25f};
		EXPECT_NEAR(driver.At(4.5), 0.5, 1e-6);
		EXPECT_NEAR(driver.At(5.5), 0.25, 1e-6);
		EXPECT_NEAR(driver.At(6.5), 0.0, 1e-6);
		EXPECT_NEAR(driver.At(7.5), 0.25, 1e-6);
	}

	TEST(Modulator, DepthOffsetAndCrossfade) {
		Driver driver;
		driver[modulator::ShapeA] = modulator::Square;
		driver[modulator::ShapeB] = modulator::SawUp;
		driver[modulator::Division] = 3;
		driver[modulator::Depth] = 50.0;
		driver[modulator::Offset] = 20.0;
		EXPECT_NEAR(driver.At(1.0), 0.7, 1e-9);
		driver[modulator::XFade] = 100.0;
		driver.moment.jumped = true;
		driver.At(0.0);
		EXPECT_NEAR(driver.At(1.0), 0.325, 1e-9);
		driver[modulator::Offset] = 90.0;
		EXPECT_EQ(driver.At(3.0), 1.0);
	}

	TEST(Modulator, EnvelopeFollowsTrigger) {
		Driver driver;
		driver[modulator::ShapeA] = modulator::Square;
		driver[modulator::Division] = 0;
		driver[modulator::Envelope] = 100.0;
		driver[modulator::Attack] = 500.0;
		driver[modulator::Decay] = 1000.0;
		driver.At(0.0);
		EXPECT_NEAR(driver.To(0.5), 0.5, 1e-6);
		EXPECT_NEAR(driver.To(2.0), 0.25, 1e-6);
		EXPECT_NEAR(driver.To(4.0), 0.0, 1e-6);
		Driver silent;
		silent[modulator::ShapeA] = modulator::Square;
		silent[modulator::Envelope] = 100.0;
		silent[modulator::Restart] = 0.0;
		EXPECT_EQ(silent.At(0.1), 0.0);
	}

	TEST(Modulator, GlideSmoothsSteps) {
		Driver driver;
		driver[modulator::ShapeA] = modulator::Square;
		driver[modulator::Division] = 3;
		driver[modulator::Glide] = 100.0;
		EXPECT_EQ(driver.At(0.0), 1.0);
		driver.To(2.0);
		EXPECT_NEAR(driver.To(2.2), std::exp(-1.0), 0.03);
	}

	TEST(Modulator, RandomIsRepeatable) {
		const auto play = [](Driver& driver) {
			std::vector<f64> values;
			driver.moment.jumped = true;
			values.push_back(driver.At(0.0));
			for (u32 step = 1; step < 8; ++step)
				values.push_back(driver.At(step * 0.25));
			driver.moment.note = true;
			driver.moment.noteBeat = 2.0;
			for (u32 step = 8; step < 16; ++step)
				values.push_back(driver.At(step * 0.25));
			return values;
		};
		Driver driver;
		driver[modulator::ShapeA] = modulator::Random;
		driver[modulator::Division] = 4;
		driver[modulator::Steps] = 8;
		const std::vector<f64> first = play(driver);
		EXPECT_EQ(play(driver), first);
		Driver other;
		other.device->values = driver.device->values;
		EXPECT_NE(play(other), first);
		other.device->GetModulator()->seed = driver.device->GetModulator()->seed;
		EXPECT_EQ(play(other), first);
		std::vector<f64> sorted = first;
		std::sort(sorted.begin(), sorted.end());
		EXPECT_EQ(std::unique(sorted.begin(), sorted.end()), sorted.end());
		EXPECT_GE(sorted.front(), 0.0);
		EXPECT_LT(sorted.back(), 1.0);
	}

	TEST(Modulator, ShapesStayInRange) {
		for (f64 t = 0.0; t < 1.0; t += 0.01) {
			for (u32 shape = 0; shape < 6; ++shape) {
				EXPECT_GE(modulator::GetShape(shape, t), 0.0);
				EXPECT_LE(modulator::GetShape(shape, t), 1.0);
			}
			for (u32 curve = 0; curve < modulator::StepCurveCount; ++curve) {
				EXPECT_GE(modulator::GetStepCurve(curve, t), 0.0);
				EXPECT_LE(modulator::GetStepCurve(curve, t), 1.0);
			}
		}
	}
}
