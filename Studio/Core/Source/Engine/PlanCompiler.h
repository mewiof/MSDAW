#pragma once

#include "Engine/Plan.h"

#include <functional>
#include <limits>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace daw {
	struct ParamRefHash {
		usize operator()(const ParamRef& param) const { return std::hash<u64>()(param.owner.value * 0x9E3779B97F4A7C15 + param.key); }
	};
	using ParamSet = std::unordered_set<ParamRef, ParamRefHash>;

	struct PlanOptions {
		bool looping = false;
		f64 loopStart = 0.0;
		f64 loopEnd = 0.0;
		ParamSet overridden;
		TrackID scope;
		f64 end = std::numeric_limits<f64>::infinity();
		bool offline = false;
		bool chaseNotes = true;
		bool metronome = false;
	};

	enum class ParamDriver : u8 {
		None,
		Automation,
		Macro,
		Modulator
	};

	class PlanCompiler {
	public:
		struct Sources {
			std::function<std::shared_ptr<Processor>(const Device&)> plugin;
			std::function<Ref<Sample>(const std::string& path)> sample;
			std::function<void(f64 sampleRate, bool offline)> prepare;
		};

		explicit PlanCompiler(Sources sources) : mSources(std::move(sources)) {}
		const Sources& GetSources() const { return mSources; }

		std::unique_ptr<RenderPlan> Compile(const Ref<Project>& project, const PlanOptions& options);
		void SetSampleRate(f64 sampleRate);
		f64 GetSampleRate() const { return mSampleRate; }
		void Trim();

		TrackRuntime* FindTrack(TrackID id) const;
		ChainRuntime* FindChain(ChainID id) const;
		DeviceRuntime* FindDevice(DeviceID id) const;
		ModulatorRuntime* FindModulator(DeviceID id) const;
		ControlRuntime* FindControl(const ParamRef& param) const;
		ParamDriver GetDriver(const ParamRef& param) const;
		template <typename Visit>
		void VisitDriven(Visit&& visit) const {
			for (const auto& [param, entry] : mControls) {
				if (entry.serial == mSerial)
					visit(param, entry.runtime->live.load(std::memory_order_relaxed));
			}
		}
		u64 GetSerial() const { return mSerial; }
	private:
		struct TrackEntry {
			std::shared_ptr<TrackRuntime> runtime;
			std::shared_ptr<StretchRuntime> stretch;
			std::shared_ptr<dsp::DelayLine> output;
		};
		struct ChainEntry {
			std::shared_ptr<ChainRuntime> runtime;
			std::shared_ptr<dsp::DelayLine> output;
		};
		struct DeviceEntry {
			std::shared_ptr<DeviceRuntime> runtime;
			std::shared_ptr<dsp::DelayLine> input;
			std::shared_ptr<dsp::DelayLine> detector;
			std::shared_ptr<dsp::DelayLine> dry;
			std::shared_ptr<NoteOutput> made;
		};
		struct ControlEntry {
			std::shared_ptr<ControlRuntime> runtime;
			u64 serial = 0;
			ParamDriver driver = ParamDriver::None;
		};
		struct ProgramEntry {
			Ref<Clip> clip;
			Ref<Sequence> sequence;
			Ref<Sample> sample;
			std::shared_ptr<const TempoMap> tempo;
			std::shared_ptr<const ClipProgram> program;
		};

		class Pass;

		std::shared_ptr<const TempoMap> GetTempo(const Project& project);
		std::shared_ptr<const ClipProgram> GetProgram(const Project& project, const Ref<Clip>& clip, const std::shared_ptr<const TempoMap>& tempo);
		std::shared_ptr<DeviceRuntime> MakeDeviceRuntime(const Device& device, std::shared_ptr<Processor> processor) const;
		DeviceEntry& GetDevice(const Device& device);
		std::shared_ptr<ControlRuntime> GetControl(const ParamRef& param, u32 latency);

		Sources mSources;
		f64 mSampleRate = 48000.0;
		u64 mSerial = 0;
		std::unordered_map<TrackID, TrackEntry> mTracks;
		std::unordered_map<ChainID, ChainEntry> mChains;
		std::unordered_map<DeviceID, DeviceEntry> mDevices;
		std::unordered_map<DeviceID, std::shared_ptr<ModulatorRuntime>> mModulators;
		std::unordered_map<ParamRef, ControlEntry, ParamRefHash> mControls;
		std::unordered_map<ClipID, ProgramEntry> mPrograms;
		u32 mStretches = 0;

		std::shared_ptr<const TempoMap> mTempo;
		f64 mTempoBPM = 0.0;
		Ref<Curve> mTempoCurve;
	};
}
