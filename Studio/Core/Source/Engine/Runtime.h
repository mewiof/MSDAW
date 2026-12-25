#pragma once

#include "Base/Types.h"
#include "DSP/Delay.h"
#include "DSP/Math.h"
#include "DSP/Stretch.h"
#include "Devices/MIDIEvent.h"
#include "Devices/Modulator.h"
#include "Devices/Processor.h"
#include "Engine/NoteStream.h"
#include "Model/Param.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <limits>
#include <memory>
#include <vector>

namespace daw {
	class PeakMeter {
	public:
		void Add(f32 left, f32 right) {
			Raise(mPeak[0], left);
			Raise(mPeak[1], right);
		}
		std::array<f32, 2> Take() { return {mPeak[0].exchange(0.0f, std::memory_order_relaxed), mPeak[1].exchange(0.0f, std::memory_order_relaxed)}; }
	private:
		static void Raise(std::atomic<f32>& peak, f32 level) {
			if (level > peak.load(std::memory_order_relaxed))
				peak.store(level, std::memory_order_relaxed);
		}

		std::atomic<f32> mPeak[2] = {0.0f, 0.0f};
	};

	struct ControlRuntime {
		explicit ControlRuntime(u32 ticks) : history(std::bit_ceil(ticks)) {}

		std::vector<f64> history;
		u64 lastTick = 0;
		std::atomic<f64> live{0.0};

		void Set(u64 tick, f64 value) {
			if (tick != lastTick + 1)
				std::fill(history.begin(), history.end(), value);
			history[tick & (history.size() - 1)] = value;
			lastTick = tick;
		}
		f64 Get(u64 tick, u32 back) const { return history[(tick - back) & (history.size() - 1)]; }
	};

	class Presence {
	public:
		bool GoesOn(const void* place, u64 clock) {
			const bool goesOn = mPlace == place && RanBefore(clock);
			mPlace = place;
			mClock = clock;
			return goesOn;
		}
		bool RanBefore(u64 clock) const { return mClock + kBlockFrames == clock; }
	private:
		const void* mPlace = nullptr;
		u64 mClock = 0;
	};

	struct FaderRuntime {
		dsp::Ramp left;
		dsp::Ramp right;
		dsp::Ramp gate;
	};

	class AppliedValues {
	public:
		void Resize(u32 count) {
			mValues = std::vector<std::atomic<f64>>(count);
			Forget();
		}
		u32 GetCount() const { return (u32)mValues.size(); }
		f64 Get(u32 index) const { return mValues[index].load(std::memory_order_relaxed); }
		void Set(u32 index, f64 value) { mValues[index].store(value, std::memory_order_relaxed); }
		void Forget() {
			for (std::atomic<f64>& value : mValues)
				value.store(std::numeric_limits<f64>::quiet_NaN(), std::memory_order_relaxed);
		}
	private:
		std::vector<std::atomic<f64>> mValues;
	};

	struct DeviceRuntime {
		std::shared_ptr<Processor> processor;
		AppliedValues applied;
		u32 revision = 0;
		u64 compared = 0;
		u64 serial = 0;
		dsp::Ramp active;
		u64 since = 0;
		Presence lines;
		Presence running;
		u64 nextNote = 0;
		MIDIList notes;
	};

	struct ModulatorRuntime {
		ModulatorVoice voice;
		bool note = false;
		f64 noteBeat = 0.0;
		std::atomic<f64> phase{0.0};
		std::atomic<f64> level{0.0};
	};

	struct ChainRuntime {
		f32 audio[2][kBlockFrames] = {};
		u64 serial = 0;
		FaderRuntime fader;
		Presence running;
		PeakMeter meter;
	};

	struct SoundingNote {
		i32 tag = 0;
		u8 pitch = 0;
		bool live = false;
		i64 off = 0;
	};

	struct StretchRuntime {
		struct Voice {
			dsp::Stretcher stretcher;
			ClipID run;
		};
		std::array<Voice, 2> voices;
		u32 last = 0;

		void Rename(ClipID from, ClipID to) {
			for (Voice& voice : voices) {
				if (voice.run == from)
					voice.run = to;
				else if (voice.run == to)
					voice.run = from;
			}
		}
	};

	struct TrackNode;

	struct TrackRuntime {
		TrackNode* node = nullptr;
		u64 serial = 0;
		f32 audio[2][kBlockFrames] = {};
		f32 detector[2][kBlockFrames] = {};
		u64 detectorClock[2] = {~0ull, ~0ull};
		MIDIList notes;
		NoteStream stream;
		std::array<SoundingNote, 256> sounding;
		u32 soundingCount = 0;
		FaderRuntime fader;
		bool asleep = true;
		bool woke = false;
		bool silent = true;

		static constexpr u32 kTailFrames = 192;
		f32 tail[2][kTailFrames] = {};
		u32 tailAt = kTailFrames;
		u32 riseFrames = 0;
		u32 riseAt = 0;

		PeakMeter meter;
	};
}
