#pragma once

#include "Base/Types.h"
#include "Engine/ClipProgram.h"
#include "Engine/Runtime.h"
#include "Model/Project.h"

#include <atomic>
#include <memory>
#include <vector>

namespace daw {
	struct ControlSlot {
		ParamRef param;
		std::shared_ptr<ControlRuntime> runtime;
		f64 value = 0.0;
	};

	struct ControlStep {
		enum class Kind : u8 {
			Curve,
			Macro,
			Modulator,
			Target
		};
		Kind kind = Kind::Curve;
		i32 slot = -1;
		const std::vector<CurvePoint>* points = nullptr;
		i32 source = -1;
		f64 constant = 0.0;
		f64 minimum = 0.0;
		f64 maximum = 1.0;
		u32 modulator = 0;
	};

	struct ModulatorNode {
		const Device* device = nullptr;
		std::shared_ptr<ModulatorRuntime> runtime;
		u32 track = 0;
		std::vector<f64> values;
		struct Driven {
			ParamKey key = 0;
			i32 slot = 0;
		};
		std::vector<Driven> driven;
		f64 level = 0.0;
		u32 cursor = 0;
	};

	struct Alignment {
		std::shared_ptr<dsp::DelayLine> line;
		u32 frames = 0;
	};

	struct FaderNode {
		f64 volumeDb = 0.0;
		f64 pan = 0.0;
		i32 volumeSlot = -1;
		i32 panSlot = -1;
		u32 position = 0;
		bool open = true;
	};

	struct RackNode;

	struct DeviceNode {
		const Device* device = nullptr;
		std::shared_ptr<DeviceRuntime> runtime;
		std::unique_ptr<RackNode> rack;

		u32 position = 0;
		u32 latency = 0;
		Alignment input;
		Alignment detector;
		i32 source = -1;
		Alignment dry;
		const NoteStream* notes = nullptr;
		u32 noteFrames = 0;
		std::shared_ptr<NoteOutput> made;

		struct Value {
			u32 index = 0;
			ParamKey key = 0;
			f64 value = 0.0;
		};
		std::vector<Value> values;
		struct Driven {
			u32 index = 0;
			ParamKey key = 0;
			i32 slot = 0;
		};
		std::vector<Driven> driven;
		std::vector<ParamEvent> events;
	};

	struct ChainNode {
		const Chain* chain = nullptr;
		std::shared_ptr<ChainRuntime> runtime;
		std::vector<DeviceNode> devices;
		FaderNode fader;
		Alignment output;
	};

	struct RackNode {
		std::vector<ChainNode> chains;
	};

	struct LaneClip {
		std::shared_ptr<const ClipProgram> program;
		i64 start = 0;
		i64 end = 0;
		ClipID run;
		const FileMap* map = nullptr;
		u32 edgeIn = 0;
		u32 edgeOut = 0;
	};

	struct TrackNode {
		const Track* track = nullptr;
		std::shared_ptr<TrackRuntime> runtime;
		std::vector<u32> inputs;
		std::vector<LaneClip> lane;
		std::shared_ptr<StretchRuntime> stretch;
		std::vector<DeviceNode> devices;
		FaderNode fader;
		Alignment output;
		bool renders = true;
		bool detected = false;

		std::vector<u32> dependents;
		u32 dependencies = 0;
	};

	struct RenderPlan {
		Ref<Project> project;
		std::shared_ptr<const TempoMap> tempo;
		f64 sampleRate = 48000.0;
		u64 serial = 0;

		std::vector<TrackNode> tracks;
		std::vector<std::atomic<u32>> waiting;
		std::vector<std::atomic<i32>> ready;
		u32 output = 0;
		u32 latency = 0;

		std::vector<ControlSlot> slots;
		std::vector<ControlStep> steps;
		std::vector<ModulatorNode> modulators;
		std::vector<std::pair<DeviceID, DeviceRuntime*>> devices;

		bool looping = false;
		f64 loopStart = 0.0;
		f64 loopEnd = 0.0;
		i64 loopStartFrame = 0;
		i64 loopEndFrame = 0;

		bool offline = false;
		bool chaseNotes = true;
		bool metronome = false;
	};
}
