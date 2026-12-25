#include "Engine/PlanCompiler.h"

#include "Devices/DeviceTypes.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace daw {
	namespace {
		constexpr f64 kEdgeOutSeconds = 0.002;
		constexpr u32 kEdgeInFrames = 16;
		constexpr i64 kShortestLoop = 64;
		constexpr u32 kShortestHistory = 1024;

		Alignment Align(std::shared_ptr<dsp::DelayLine>& line, u32 channels, u32 frames) {
			if (frames > 0 && (!line || line->GetMaximumDelay() < frames)) {
				auto longer = std::make_shared<dsp::DelayLine>(channels, frames + frames / 2);
				if (line)
					longer->Replace(line);
				line = std::move(longer);
			}
			return {line, frames};
		}
	}

	class PlanCompiler::Pass {
	public:
		Pass(PlanCompiler& compiler, const Ref<Project>& project, const PlanOptions& options);

		std::unique_ptr<RenderPlan> Run();
	private:
		struct Driver {
			ControlStep::Kind kind = ControlStep::Kind::Curve;
			const Curve* curve = nullptr;
			const Device* rack = nullptr;
			const Mapping* mapping = nullptr;
			u32 modulator = 0;
			const ModulatorTarget* target = nullptr;
		};

		void Visit(const Track& track);
		void VisitSources(const std::vector<Ref<Device>>& devices);
		void VisitOutside();

		void Listen(const Track& track, bool parentRenders, bool solo, bool insideSolo);
		static bool HasSolo(const std::vector<Ref<Track>>& tracks);

		void CollectCurves(OwnerID owner, const std::vector<Ref<Curve>>& curves, const DeviceType* type);
		void CollectDevices(const std::vector<Ref<Device>>& devices, u32 track, bool active);
		void Drive(const ParamRef& param, const Driver& driver);
		i32 ResolveSlot(const ParamRef& param);
		void ResolveModulator(u32 index);
		i32 GetSlot(OwnerID owner, ParamKey key) const;

		struct Flow {
			u32 late = 0;
			const NoteStream* notes = nullptr;
			u32 notesLate = 0;
		};
		void BuildTrack(u32 index);
		std::vector<LaneClip> BuildLane(const Track& track) const;
		std::vector<DeviceNode> BuildDevices(const std::vector<Ref<Device>>& devices, u32 track, Flow& flow);
		std::unique_ptr<RackNode> BuildRack(const Rack& rack, u32 track, Flow& flow);
		FaderNode BuildFader(OwnerID owner, const Mixer& mixer, u32 position) const;
		void BuildValues(const Device& device, DeviceNode& node) const;

		PlanCompiler& mCompiler;
		const PlanOptions& mOptions;
		std::unique_ptr<RenderPlan> mPlan = std::make_unique<RenderPlan>();
		const Project& mProject;
		const Track* mRoot = nullptr;

		std::unordered_map<TrackID, u32> mIndices;
		std::vector<TrackID> mVisiting;
		std::vector<u32> mLatencies;

		std::unordered_map<ParamRef, Driver, ParamRefHash> mDrivers;
		std::unordered_map<ParamRef, i32, ParamRefHash> mSlots;
		std::unordered_map<u64, std::vector<i32>> mSlotsOfOwner;
		std::vector<bool> mResolved;
	};

	PlanCompiler::Pass::Pass(PlanCompiler& compiler, const Ref<Project>& project, const PlanOptions& options) : mCompiler(compiler), mOptions(options), mProject(*project) {
		mPlan->project = project;
		mPlan->tempo = compiler.GetTempo(*project);
		mPlan->sampleRate = compiler.mSampleRate;
		mPlan->serial = ++compiler.mSerial;
		mPlan->offline = options.offline;
		mPlan->chaseNotes = options.chaseNotes;
		mPlan->metronome = options.metronome;
		mPlan->loopStart = options.loopStart;
		mPlan->loopEnd = options.loopEnd;
		mPlan->loopStartFrame = mPlan->tempo->GetFrame(options.loopStart, mPlan->sampleRate);
		mPlan->loopEndFrame = mPlan->tempo->GetFrame(options.loopEnd, mPlan->sampleRate);
		mPlan->looping = options.looping && mPlan->loopEndFrame - mPlan->loopStartFrame >= kShortestLoop;
	}

	std::unique_ptr<RenderPlan> PlanCompiler::Pass::Run() {
		mRoot = mOptions.scope ? find::TrackByID(mProject, mOptions.scope) : nullptr;
		if (!mRoot)
			mRoot = mProject.master.get();
		Visit(*mRoot);
		if (!mRoot->IsMaster())
			VisitOutside();
		mPlan->output = mIndices.at(mRoot->id);
		for (u32 i = 0; i < mPlan->tracks.size(); ++i) {
			find::ForEachDevice(mPlan->tracks[i].track->devices, [&](const Device& device) {
				const Sidechain* sidechain = device.GetSidechain();
				if (const auto source = sidechain ? mIndices.find(sidechain->source) : mIndices.end(); source != mIndices.end())
					mPlan->tracks[source->second].detected = true;
			});
		}
		Listen(*mProject.master, true, mRoot->IsMaster() && HasSolo(mProject.tracks), false);
		if (!mRoot->IsMaster())
			Listen(*mRoot, true, false, false);

		for (u32 i = 0; i < mPlan->tracks.size(); ++i) {
			const Track& track = *mPlan->tracks[i].track;
			CollectCurves(track.id, track.curves, nullptr);
			CollectDevices(track.devices, i, true);
		}
		mResolved.resize(mPlan->modulators.size());
		for (const auto& [param, driver] : mDrivers)
			ResolveSlot(param);
		for (u32 i = 0; i < mPlan->modulators.size(); ++i)
			ResolveModulator(i);

		mLatencies.resize(mPlan->tracks.size());
		for (u32 i = 0; i < mPlan->tracks.size(); ++i)
			BuildTrack(i);
		mPlan->latency = mLatencies[mPlan->output] + mPlan->tracks[mPlan->output].output.frames;
		const u32 latest = *std::max_element(mLatencies.begin(), mLatencies.end());
		for (ControlSlot& slot : mPlan->slots)
			slot.runtime = mCompiler.GetControl(slot.param, latest);
		mPlan->waiting = std::vector<std::atomic<u32>>(mPlan->tracks.size());
		mPlan->ready = std::vector<std::atomic<i32>>(mPlan->tracks.size());
		return std::move(mPlan);
	}

	void PlanCompiler::Pass::Visit(const Track& track) {
		if (mIndices.contains(track.id))
			return;
		mVisiting.push_back(track.id);
		std::vector<u32> inputs;
		for (const Ref<Track>& child : track.IsMaster() ? mProject.tracks : track.children) {
			Visit(*child);
			inputs.push_back(mIndices.at(child->id));
		}
		VisitSources(track.devices);
		mVisiting.pop_back();
		mIndices[track.id] = (u32)mPlan->tracks.size();
		TrackNode& node = mPlan->tracks.emplace_back();
		node.track = &track;
		node.inputs = std::move(inputs);
		node.renders = false;
	}

	void PlanCompiler::Pass::VisitSources(const std::vector<Ref<Device>>& devices) {
		find::ForEachDevice(devices, [&](const Device& device) {
			const Sidechain* sidechain = device.GetSidechain();
			const Track* source = sidechain ? find::TrackByID(mProject, sidechain->source) : nullptr;
			if (source && std::none_of(mVisiting.begin(), mVisiting.end(), [&](TrackID id) { return source->IsMaster() || find::IsInside(*source, id); }))
				Visit(*source);
		});
	}

	// alone a track should sound like in the song: with the groups it listens to and the modulators that move it
	void PlanCompiler::Pass::VisitOutside() {
		const auto isMoved = [&](const ModulatorTarget& target) {
			const Track* track = target.enabled ? find::TrackOfOwner(mProject, target.param.owner) : nullptr;
			return track && mIndices.contains(track->id);
		};
		const auto visit = [&](const Track& track) {
			find::ForEachDevice(track.devices, [&](const Device& device) {
				const Modulator* modulator = device.GetModulator();
				if (modulator && device.enabled && std::any_of(modulator->targets.begin(), modulator->targets.end(), isMoved))
					Visit(track);
			});
			if (mIndices.contains(track.id))
				VisitSources(track.devices);
		};
		for (usize before = 0; before != mPlan->tracks.size();) {
			before = mPlan->tracks.size();
			visit(*mProject.master);
			find::ForEachTrack(mProject.tracks, [&](const Track& track, u32) { visit(track); });
		}
	}

	bool PlanCompiler::Pass::HasSolo(const std::vector<Ref<Track>>& tracks) {
		return std::any_of(tracks.begin(), tracks.end(), [](const Ref<Track>& track) { return track->mixer.solo || HasSolo(track->children); });
	}

	void PlanCompiler::Pass::Listen(const Track& track, bool parentRenders, bool solo, bool insideSolo) {
		const auto found = mIndices.find(track.id);
		TrackNode* node = found != mIndices.end() ? &mPlan->tracks[found->second] : nullptr;
		const bool detected = node && node->detected;
		const bool root = &track == mRoot;
		const bool excluded = solo && !root && !track.mixer.solo && !insideSolo && !HasSolo(track.children);
		const bool muted = track.mixer.mute && !track.mixer.solo && (!root || track.IsMaster());
		const bool open = !excluded && !muted;
		const bool renders = detected || (parentRenders && open);
		if (node) {
			node->fader.open = open;
			node->renders = renders;
		}
		const bool soloInside = solo && !(excluded && detected);
		for (const Ref<Track>& child : track.IsMaster() ? mProject.tracks : track.children)
			Listen(*child, renders, soloInside, insideSolo || track.mixer.solo);
	}

	static u32 GetRank(ControlStep::Kind kind) {
		switch (kind) {
		case ControlStep::Kind::Target:
			return 2;
		case ControlStep::Kind::Macro:
			return 1;
		default:
			return 0;
		}
	}

	void PlanCompiler::Pass::Drive(const ParamRef& param, const Driver& driver) {
		const auto [entry, isNew] = mDrivers.try_emplace(param, driver);
		if (!isNew && GetRank(driver.kind) >= GetRank(entry->second.kind))
			entry->second = driver;
	}

	void PlanCompiler::Pass::CollectCurves(OwnerID owner, const std::vector<Ref<Curve>>& curves, const DeviceType* type) {
		for (const Ref<Curve>& curve : curves) {
			const ParamRef param = {owner, curve->key, {}};
			if (curve->points.empty() || curve->key == kUnresolvedParam || mOptions.overridden.contains(param))
				continue;
			if (type && (curve->key >= type->params.size() || !type->params[curve->key].automatable))
				continue;
			if (owner.value == mProject.master->id.value && curve->key == (ParamKey)MixerParam::BPM)
				continue;
			Driver driver;
			driver.curve = curve.get();
			Drive(param, driver);
		}
	}

	void PlanCompiler::Pass::CollectDevices(const std::vector<Ref<Device>>& devices, u32 track, bool active) {
		for (const Ref<Device>& device : devices) {
			CollectCurves(device->id, device->curves, device->GetPlugin() ? nullptr : FindDeviceType(device->type));
			const bool on = active && device->enabled;
			if (const Rack* rack = device->GetRack()) {
				for (const Mapping& mapping : rack->mappings) {
					Driver driver;
					driver.kind = ControlStep::Kind::Macro;
					driver.rack = device.get();
					driver.mapping = &mapping;
					if (on)
						Drive(mapping.target, driver);
				}
				for (const Ref<Chain>& chain : rack->chains) {
					CollectCurves(chain->id, chain->curves, nullptr);
					CollectDevices(chain->devices, track, on);
				}
			}
			if (const Modulator* modulator = device->GetModulator(); modulator && on) {
				Driver driver;
				driver.kind = ControlStep::Kind::Target;
				driver.modulator = (u32)mPlan->modulators.size();
				for (const ModulatorTarget& target : modulator->targets) {
					driver.target = &target;
					if (target.enabled)
						Drive(target.param, driver);
				}
				ModulatorNode& node = mPlan->modulators.emplace_back();
				node.device = device.get();
				node.track = track;
				node.values = device->values;
				std::shared_ptr<ModulatorRuntime>& runtime = mCompiler.mModulators[device->id];
				if (!runtime)
					runtime = std::make_shared<ModulatorRuntime>();
				node.runtime = runtime;
			}
		}
	}

	i32 PlanCompiler::Pass::ResolveSlot(const ParamRef& param) {
		const auto driver = mDrivers.find(param);
		if (driver == mDrivers.end())
			return -1;
		const auto [slot, isNew] = mSlots.try_emplace(param, (i32)mPlan->slots.size());
		const i32 index = slot->second;
		if (!isNew)
			return index;
		ControlEntry& entry = mCompiler.mControls[param];
		entry.serial = mPlan->serial;
		entry.driver = driver->second.target ? ParamDriver::Modulator : driver->second.mapping ? ParamDriver::Macro : ParamDriver::Automation;
		mPlan->slots.push_back({param, nullptr, entry.runtime ? entry.runtime->live.load(std::memory_order_relaxed) : 0.0});
		mSlotsOfOwner[param.owner.value].push_back(index);

		ControlStep step;
		step.kind = driver->second.kind;
		step.slot = index;
		if (const Curve* curve = driver->second.curve)
			step.points = &curve->points;
		if (const Mapping* mapping = driver->second.mapping) {
			const ParamKey macro = rack::MacroParam(mapping->macro);
			step.source = ResolveSlot({driver->second.rack->id, macro, {}});
			step.constant = driver->second.rack->values[macro];
			step.minimum = mapping->minimum;
			step.maximum = mapping->maximum;
		}
		if (const ModulatorTarget* target = driver->second.target) {
			ResolveModulator(driver->second.modulator);
			step.modulator = driver->second.modulator;
			step.minimum = target->minimum;
			step.maximum = target->maximum;
		}
		mPlan->steps.push_back(step);
		return index;
	}

	void PlanCompiler::Pass::ResolveModulator(u32 index) {
		if (mResolved[index])
			return;
		mResolved[index] = true;
		const Device& device = *mPlan->modulators[index].device;
		for (ParamKey key = 0; key < device.values.size(); ++key) {
			if (const i32 slot = ResolveSlot({device.id, key, {}}); slot >= 0)
				mPlan->modulators[index].driven.push_back({key, slot});
		}
		ControlStep step;
		step.kind = ControlStep::Kind::Modulator;
		step.modulator = index;
		mPlan->steps.push_back(step);
	}

	i32 PlanCompiler::Pass::GetSlot(OwnerID owner, ParamKey key) const {
		const auto found = mSlotsOfOwner.find(owner.value);
		if (found == mSlotsOfOwner.end())
			return -1;
		for (const i32 slot : found->second) {
			if (mPlan->slots[slot].param.key == key)
				return slot;
		}
		return -1;
	}

	void PlanCompiler::Pass::BuildTrack(u32 index) {
		TrackNode& node = mPlan->tracks[index];
		const Track& track = *node.track;
		TrackEntry& entry = mCompiler.mTracks[track.id];
		if (!entry.runtime)
			entry.runtime = std::make_shared<TrackRuntime>();
		node.runtime = entry.runtime;
		node.lane = BuildLane(track);
		if (!entry.stretch && std::any_of(node.lane.begin(), node.lane.end(), [](const LaneClip& clip) { return clip.program->audio && clip.program->audio->stretched; })) {
			entry.stretch = std::make_shared<StretchRuntime>();
			// all tracks have the same grid, without different leads they'd work in the same block
			const f64 lead = dsp::Wrap(mCompiler.mStretches++ * std::numbers::phi);
			for (StretchRuntime::Voice& voice : entry.stretch->voices)
				voice.stretcher.SetLead(lead);
		}
		node.stretch = entry.stretch;

		Flow flow;
		flow.notes = &entry.runtime->stream;
		for (const u32 input : node.inputs)
			flow.late = std::max(flow.late, mLatencies[input]);
		for (const u32 input : node.inputs) {
			TrackNode& child = mPlan->tracks[input];
			child.output = Align(mCompiler.mTracks[child.track->id].output, 2, flow.late - mLatencies[input]);
			child.dependents.push_back(index);
			++node.dependencies;
		}
		node.devices = BuildDevices(track.devices, index, flow);
		const bool open = node.fader.open;
		node.fader = BuildFader(track.id, track.mixer, flow.late);
		node.fader.open = open;
		mLatencies[index] = flow.late;
	}

	std::vector<LaneClip> PlanCompiler::Pass::BuildLane(const Track& track) const {
		std::vector<LaneClip> lane;
		const i64 last = std::isfinite(mOptions.end) ? mPlan->tempo->GetFrame(mOptions.end, mPlan->sampleRate) : std::numeric_limits<i64>::max();
		for (const Ref<Clip>& clip : track.clips) {
			if (!clip->enabled || clip->start >= mOptions.end)
				continue;
			LaneClip entry;
			entry.program = mCompiler.GetProgram(mProject, clip, mPlan->tempo);
			entry.start = entry.program->start;
			entry.end = std::min(entry.program->end, last);
			entry.run = clip->id;
			const AudioProgram* audio = entry.program->audio.get();
			if (audio) {
				entry.map = &audio->map;
				entry.edgeIn = clip->GetAudio()->offset > 0.0 ? kEdgeInFrames : 0;
				entry.edgeOut = (u32)(kEdgeOutSeconds * mPlan->sampleRate);
			}
			if (!lane.empty()) {
				LaneClip& before = lane.back();
				before.end = std::min(before.end, entry.start);
				const AudioProgram* earlier = before.program->audio.get();
				if (audio && earlier && before.end == entry.start && earlier->fadeOut == 0 && audio->fadeIn == 0 && earlier->ContinuesInto(*audio, entry.start)) {
					entry.run = before.run;
					entry.map = before.map;
					entry.edgeIn = 0;
					before.edgeOut = 0;
				}
			}
			lane.push_back(std::move(entry));
		}
		return lane;
	}

	FaderNode PlanCompiler::Pass::BuildFader(OwnerID owner, const Mixer& mixer, u32 position) const {
		FaderNode node;
		node.volumeDb = mixer.volumeDb;
		node.pan = mixer.pan;
		node.volumeSlot = GetSlot(owner, (ParamKey)MixerParam::Volume);
		node.panSlot = GetSlot(owner, (ParamKey)MixerParam::Pan);
		node.position = position;
		return node;
	}

	void PlanCompiler::Pass::BuildValues(const Device& device, DeviceNode& node) const {
		const Processor* processor = node.runtime->processor.get();
		if (!processor)
			return;
		const u32 count = processor->GetParamCount();
		const auto add = [&](ParamKey key, f64 value) {
			if (const u32 index = processor->FindParam(key); index < count && GetSlot(device.id, key) < 0)
				node.values.push_back({index, key, value});
		};
		if (const Plugin* plugin = device.GetPlugin()) {
			for (const PluginParamValue& value : plugin->values)
				add(value.key, value.value);
		} else {
			for (ParamKey key = 0; key < device.values.size(); ++key)
				add(key, device.values[key]);
		}
		if (const auto found = mSlotsOfOwner.find(device.id.value); found != mSlotsOfOwner.end()) {
			for (const i32 slot : found->second) {
				const ParamKey key = mPlan->slots[slot].param.key;
				if (const u32 index = processor->FindParam(key); index < count)
					node.driven.push_back({index, key, slot});
			}
		}
		node.events.reserve(node.values.size() + node.driven.size() * (kBlockFrames / kControlFrames));
	}

	std::vector<DeviceNode> PlanCompiler::Pass::BuildDevices(const std::vector<Ref<Device>>& devices, u32 track, Flow& flow) {
		std::vector<DeviceNode> nodes;
		nodes.reserve(devices.size());
		for (const Ref<Device>& device : devices) {
			DeviceEntry& entry = mCompiler.GetDevice(*device);
			DeviceNode& node = nodes.emplace_back();
			node.device = device.get();
			node.runtime = entry.runtime;
			node.on = device->enabled;
			const Sidechain* sidechain = device->GetSidechain();
			const auto source = sidechain ? mIndices.find(sidechain->source) : mIndices.end();
			if (source != mIndices.end()) {
				node.source = (i32)source->second;
				u32 delay = 0;
				if (source->second < track) {
					const u32 sourceLate = mLatencies[source->second];
					if (sourceLate > flow.late) {
						node.input = Align(entry.input, 2, sourceLate - flow.late);
						flow.late = sourceLate;
					}
					delay = flow.late - sourceLate;
					mPlan->tracks[source->second].dependents.push_back(track);
					++mPlan->tracks[track].dependencies;
				}
				node.detector = Align(entry.detector, 1, delay);
			}
			if (!node.input.line)
				node.input = Align(entry.input, 2, 0);
			node.position = flow.late;
			node.notes = flow.notes;
			node.noteFrames = flow.late - flow.notesLate;
			if (const Rack* rack = device->GetRack()) {
				node.rack = BuildRack(*rack, track, flow);
				node.latency = flow.late - node.position;
			} else {
				BuildValues(*device, node);
				node.latency = node.runtime->processor ? node.runtime->processor->GetLatency(*device) : 0;
				flow.late += node.latency;
			}
			if (const Plugin* plugin = device->GetPlugin(); plugin && plugin->makesNotes && device->enabled && node.runtime->processor) {
				if (!entry.made)
					entry.made = std::make_shared<NoteOutput>();
				node.made = entry.made;
				flow.notes = &entry.made->stream;
				flow.notesLate = flow.late;
			}
			node.dry = Align(entry.dry, 2, node.latency);
		}
		return nodes;
	}

	std::unique_ptr<RackNode> PlanCompiler::Pass::BuildRack(const Rack& rack, u32 track, Flow& flow) {
		auto node = std::make_unique<RackNode>();
		node->chains.reserve(rack.chains.size());
		const bool solo = std::any_of(rack.chains.begin(), rack.chains.end(), [](const Ref<Chain>& chain) { return chain->mixer.solo; });
		u32 latest = flow.late;
		std::vector<u32> ends;
		for (const Ref<Chain>& chain : rack.chains) {
			ChainEntry& entry = mCompiler.mChains[chain->id];
			if (!entry.runtime)
				entry.runtime = std::make_shared<ChainRuntime>();
			ChainNode& chainNode = node->chains.emplace_back();
			chainNode.chain = chain.get();
			chainNode.runtime = entry.runtime;
			Flow inside = flow;
			chainNode.devices = BuildDevices(chain->devices, track, inside);
			chainNode.fader = BuildFader(chain->id, chain->mixer, inside.late);
			chainNode.fader.open = solo ? chain->mixer.solo : !chain->mixer.mute;
			ends.push_back(inside.late);
			latest = std::max(latest, inside.late);
		}
		for (usize i = 0; i < ends.size(); ++i)
			node->chains[i].output = Align(mCompiler.mChains[rack.chains[i]->id].output, 2, latest - ends[i]);
		flow.late = latest;
		return node;
	}

	std::unique_ptr<RenderPlan> PlanCompiler::Compile(const Ref<Project>& project, const PlanOptions& options) {
		return Pass(*this, project, options).Run();
	}

	std::shared_ptr<const TempoMap> PlanCompiler::GetTempo(const Project& project) {
		Ref<Curve> curve;
		for (const Ref<Curve>& entry : project.master->curves) {
			if (entry->key == (ParamKey)MixerParam::BPM)
				curve = entry;
		}
		if (!mTempo || mTempoBPM != project.bpm || mTempoCurve != curve) {
			mTempo = std::make_shared<const TempoMap>(MakeTempoMap(project));
			mTempoBPM = project.bpm;
			mTempoCurve = std::move(curve);
		}
		return mTempo;
	}

	std::shared_ptr<const ClipProgram> PlanCompiler::GetProgram(const Project& project, const Ref<Clip>& clip, const std::shared_ptr<const TempoMap>& tempo) {
		Ref<Sequence> sequence;
		Ref<Sample> sample;
		if (const MIDIClip* midi = clip->GetMIDI()) {
			const auto found = std::lower_bound(project.sequences.begin(), project.sequences.end(), midi->sequence, [](const Ref<Sequence>& entry, SequenceID id) { return entry->id < id; });
			if (found != project.sequences.end() && (*found)->id == midi->sequence)
				sequence = *found;
		} else {
			sample = mSources.sample(clip->GetAudio()->path);
		}
		ProgramEntry& entry = mPrograms[clip->id];
		if (!entry.program || entry.clip != clip || entry.sequence != sequence || entry.sample != sample || entry.tempo != tempo) {
			entry.program = programs::Make(*clip, sequence.get(), sample, tempo, mSampleRate);
			entry.clip = clip;
			entry.sequence = std::move(sequence);
			entry.sample = std::move(sample);
			entry.tempo = tempo;
		}
		return entry.program;
	}

	std::shared_ptr<DeviceRuntime> PlanCompiler::MakeDeviceRuntime(const Device& device, std::shared_ptr<Processor> processor) const {
		auto runtime = std::make_shared<DeviceRuntime>();
		if (processor) {
			runtime->applied.Resize(processor->GetParamCount());
			runtime->revision = processor->GetParamRevision();
			const auto apply = [&](ParamKey key, f64 value) {
				if (const u32 index = processor->FindParam(key); index < runtime->applied.GetCount()) {
					processor->SetValue(key, value);
					runtime->applied.Set(index, value);
				}
			};
			for (ParamKey key = 0; key < device.values.size(); ++key)
				apply(key, device.values[key]);
			if (const Plugin* plugin = device.GetPlugin()) {
				for (const PluginParamValue& value : plugin->values)
					apply(value.key, value.value);
			}
		}
		runtime->processor = std::move(processor);
		return runtime;
	}

	PlanCompiler::DeviceEntry& PlanCompiler::GetDevice(const Device& device) {
		DeviceEntry& entry = mDevices[device.id];
		if (device.GetPlugin()) {
			std::shared_ptr<Processor> processor = mSources.plugin(device);
			if (!entry.runtime || entry.runtime->processor != processor || (processor && entry.runtime->revision != processor->GetParamRevision()))
				entry.runtime = MakeDeviceRuntime(device, std::move(processor));
		} else if (!entry.runtime) {
			std::shared_ptr<Processor> processor = MakeBuiltInProcessor(device.type);
			if (processor)
				processor->Prepare(mSampleRate);
			entry.runtime = MakeDeviceRuntime(device, std::move(processor));
		}
		return entry;
	}

	std::shared_ptr<ControlRuntime> PlanCompiler::GetControl(const ParamRef& param, u32 latency) {
		std::shared_ptr<ControlRuntime>& runtime = mControls[param].runtime;
		const u32 ticks = (latency + 2 * kBlockFrames) / kControlFrames;
		if (!runtime || runtime->history.size() < ticks) {
			auto longer = std::make_shared<ControlRuntime>(std::max(ticks + ticks / 2, kShortestHistory));
			longer->live.store(runtime ? runtime->live.load(std::memory_order_relaxed) : 0.0, std::memory_order_relaxed);
			runtime = std::move(longer);
		}
		return runtime;
	}

	void PlanCompiler::SetSampleRate(f64 sampleRate) {
		mSampleRate = sampleRate;
		mTracks.clear();
		mChains.clear();
		mDevices.clear();
		mModulators.clear();
		mControls.clear();
		mPrograms.clear();
	}

	void PlanCompiler::Trim() {
		const auto unused = [](const auto& entry) { return entry.second.runtime.use_count() == 1; };
		std::erase_if(mTracks, unused);
		std::erase_if(mChains, unused);
		std::erase_if(mDevices, unused);
		std::erase_if(mModulators, [](const auto& entry) { return entry.second.use_count() == 1; });
		std::erase_if(mControls, unused);
		std::erase_if(mPrograms, [](const auto& entry) { return entry.second.program.use_count() == 1; });
	}

	TrackRuntime* PlanCompiler::FindTrack(TrackID id) const {
		const auto found = mTracks.find(id);
		return found != mTracks.end() ? found->second.runtime.get() : nullptr;
	}

	ChainRuntime* PlanCompiler::FindChain(ChainID id) const {
		const auto found = mChains.find(id);
		return found != mChains.end() ? found->second.runtime.get() : nullptr;
	}

	DeviceRuntime* PlanCompiler::FindDevice(DeviceID id) const {
		const auto found = mDevices.find(id);
		return found != mDevices.end() ? found->second.runtime.get() : nullptr;
	}

	ModulatorRuntime* PlanCompiler::FindModulator(DeviceID id) const {
		const auto found = mModulators.find(id);
		return found != mModulators.end() ? found->second.get() : nullptr;
	}

	ControlRuntime* PlanCompiler::FindControl(const ParamRef& param) const {
		const auto found = mControls.find(param);
		return found != mControls.end() && found->second.serial == mSerial ? found->second.runtime.get() : nullptr;
	}

	ParamDriver PlanCompiler::GetDriver(const ParamRef& param) const {
		const auto found = mControls.find(param);
		return found != mControls.end() && found->second.serial == mSerial ? found->second.driver : ParamDriver::None;
	}
}
