#pragma once

#include "Base/Types.h"
#include "Devices/MIDIEvent.h"
#include "Devices/Monitor.h"
#include "Model/Device.h"
#include "Time/TempoMap.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace daw {
	inline constexpr u32 kBlockFrames = 256;
	inline constexpr u32 kControlFrames = 32;

	struct ParamEvent {
		u32 frame = 0;
		ParamKey key = 0;
		f64 value = 0.0;
	};

	struct PlayState {
		bool playing = false;
		bool jumped = false;
		i64 frame = 0;
		f64 beat = 0.0;
		f64 bpm = 120.0;
		TimeSignature signature;
		bool looping = false;
		f64 loopStart = 0.0;
		f64 loopEnd = 0.0;
		u64 clock = 0;
		f64 sampleRate = 48000.0;
		bool offline = false;

		f64 GetBeatsPerFrame() const { return bpm / 60.0 / sampleRate; }
	};

	struct ProcessContext {
		f32* left = nullptr;
		f32* right = nullptr;
		u32 frames = 0;
		std::span<const MIDIEvent> notes;
		MIDIList* made = nullptr;
		std::span<const ParamEvent> params;
		const f32* detector = nullptr;
		u32 latency = 0;
		PlayState play;
		bool forgot = false;
	};

	class Processor {
	public:
		virtual ~Processor() = default;

		virtual void Prepare(f64 sampleRate) = 0;
		virtual void SetValue(ParamKey key, f64 value) = 0;

		virtual u32 GetParamCount() const = 0;
		virtual u32 FindParam(ParamKey key) const { return std::min((u32)key, GetParamCount()); }
		virtual u32 GetParamRevision() const { return 0; }
		virtual u32 GetLatency(const Device&) const { return 0; }
		virtual std::shared_ptr<DeviceMonitor> GetMonitor() const { return nullptr; }

		virtual void Process(ProcessContext& context) = 0;
		virtual void Reset() = 0;
	};

	class BuiltInProcessor : public Processor {
	public:
		void Prepare(f64 sampleRate) final;
		void SetValue(ParamKey key, f64 value) final;
		u32 GetParamCount() const final { return (u32)mValues.size(); }
		void Process(ProcessContext& context) final;
		void Reset() final;
	protected:
		explicit BuiltInProcessor(std::string_view typeID);

		f32 Get(ParamKey key) const { return (f32)mValues[key]; }
		u32 GetIndex(ParamKey key) const { return (u32)std::lround(mValues[key]); }
		bool IsOn(ParamKey key) const { return mValues[key] > 0.5; }
		std::span<const f64> GetValues() const { return mValues; }
		f64 GetRate() const { return mRate; }

		virtual void PrepareBuffers() {}
		virtual void UpdateValues(bool snap) { (void)snap; }
		virtual void ResetState() = 0;
		virtual void Render(ProcessContext& context, u32 begin, u32 end) = 0;
	private:
		std::vector<f64> mValues;
		f64 mRate = 48000.0;
		bool mChanged = true;
		bool mSnap = true;
	};

	std::unique_ptr<Processor> MakeBuiltInProcessor(std::string_view typeID);
}
