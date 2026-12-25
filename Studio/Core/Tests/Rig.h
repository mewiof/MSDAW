#pragma once

#include "Base/Queue.h"
#include "DSP/Math.h"
#include "Devices/DeviceTypes.h"
#include "Devices/Processor.h"

#include <gtest/gtest.h>

#include <functional>
#include <string_view>
#include <vector>

namespace daw::test {
	struct Stereo {
		std::vector<f32> left;
		std::vector<f32> right;

		explicit Stereo(usize frames = 0) : left(frames), right(frames) {}
		usize GetFrames() const { return left.size(); }
	};

	inline Stereo MakeSignal(usize frames, const std::function<f64(usize)>& at) {
		Stereo signal(frames);
		for (usize i = 0; i < frames; ++i) {
			signal.left[i] = (f32)at(i);
			signal.right[i] = signal.left[i];
		}
		return signal;
	}

	inline Stereo MakeSine(usize frames, f64 hertz, f64 level, f64 rate = 48000.0) {
		return MakeSignal(frames, [&](usize i) { return level * std::sin(dsp::kTau * hertz * (f64)i / rate); });
	}

	inline f64 GetPeak(const std::vector<f32>& samples, usize from = 0) {
		f64 peak = 0.0;
		for (usize i = from; i < samples.size(); ++i)
			peak = std::max(peak, (f64)std::abs(samples[i]));
		return peak;
	}

	inline f64 GetSteepest(const std::vector<f32>& samples, usize from = 1) {
		f64 steepest = 0.0;
		for (usize i = std::max<usize>(from, 1); i < samples.size(); ++i)
			steepest = std::max(steepest, (f64)std::abs(samples[i] - samples[i - 1]));
		return steepest;
	}

	inline f64 GetLevel(const std::vector<f32>& samples, usize from) {
		f64 sum = 0.0;
		for (usize i = from; i < samples.size(); ++i)
			sum += (f64)samples[i] * samples[i];
		return std::sqrt(2.0 * sum / (f64)(samples.size() - from));
	}

	class Rig {
	public:
		explicit Rig(std::string_view type, f64 rate = 48000.0) : device(std::make_shared<Device>(*MakeDevice(type))), processor(MakeBuiltInProcessor(type)) {
			play.sampleRate = rate;
			processor->Prepare(rate);
		}

		void Set(std::string_view id, f64 value) {
			const ParamSpec* spec = FindParam(*FindDeviceType(device->type), id);
			ASSERT_NE(spec, nullptr) << id;
			device->values[spec->key] = value;
			processor->SetValue(spec->key, value);
		}

		Stereo Run(Stereo signal, const std::vector<f32>& detector = {}) {
			for (usize at = 0; at < signal.GetFrames(); at += kBlockFrames) {
				ProcessContext context;
				context.left = signal.left.data() + at;
				context.right = signal.right.data() + at;
				context.frames = (u32)std::min<usize>(kBlockFrames, signal.GetFrames() - at);
				context.detector = detector.empty() ? nullptr : detector.data() + at;
				context.latency = processor->GetLatency(*device);
				context.play = play;
				processor->Process(context);
				play.clock += context.frames;
				play.jumped = false;
				if (play.playing) {
					play.frame += context.frames;
					play.beat += context.frames * play.GetBeatsPerFrame();
				}
			}
			return signal;
		}

		std::shared_ptr<Device> device;
		std::unique_ptr<Processor> processor;
		PlayState play;
	};
}
