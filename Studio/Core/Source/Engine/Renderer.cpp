#include "Engine/Renderer.h"

#include "Engine/ClipPlayer.h"

#include <immintrin.h>

#include <algorithm>
#include <utility>

namespace daw {
	namespace {
		constexpr u32 kSwitchFrames = 240;
		constexpr f32 kBusy = 0.12f;
		constexpr f32 kBusyFall = 0.995f;
	}

	Renderer::Renderer(u32 threads) : mPool(threads) {
		mTimeline.Add({0, 0, false, false});
		mPublishedClock.store(mClock);
	}

	Renderer::~Renderer() {
		delete mPending.exchange(nullptr);
		delete mPlan;
		Collect();
	}

	void Renderer::Submit(std::unique_ptr<RenderPlan> plan) {
		delete mPending.exchange(plan.release(), std::memory_order_acq_rel);
	}

	void Renderer::Collect() {
		RenderPlan* plan = nullptr;
		while (mRetired.Pop(plan))
			delete plan;
	}

	void Renderer::TakePlan() {
		if (!mPending.load(std::memory_order_relaxed) || mRetired.IsFull())
			return;
		if (RenderPlan* plan = mPending.exchange(nullptr, std::memory_order_acquire))
			Adopt(plan);
	}

	void Renderer::Adopt(RenderPlan* plan) {
		RenderPlan* before = mPlan;
		const i64 frame = mFrame;
		if (before && (before->tempo != plan->tempo || before->sampleRate != plan->sampleRate)) {
			const auto convert = [&](i64 at) { return plan->tempo->GetFrame(before->tempo->GetBeatAtFrame(at, before->sampleRate), plan->sampleRate); };
			const u32 late = std::max(before->latency, plan->latency);
			mTimeline.Renumber(mClock - late, late, convert);
			mFrame = convert(mFrame);
			if (frame < before->loopEndFrame && plan->loopEnd == before->loopEnd)
				mFrame = std::min(mFrame, plan->loopEndFrame - 1);
			mPlayedUntil = convert(mPlayedUntil);
			mTimeline.Add({mClock, mFrame, mPlaying, false});
		}
		for (TrackNode& node : plan->tracks) {
			TrackRuntime& track = *node.runtime;
			if (!track.node) {
				track.notes.Clear();
				track.stream.Forget();
				track.soundingCount = 0;
				track.asleep = true;
				track.fader.gate.Snap(0.0f);
				continue;
			}
			if (!mWasPlaying || track.asleep)
				continue;
			mSequencer.Reconcile(node, mFrame);
			const LaneClip* old = clip_player::FindAudio(track.node->lane, frame);
			const LaneClip* now = clip_player::FindAudio(node.lane, mFrame);
			if ((old || now) && !(old && now && frame == mFrame && old->program->audio->ContinuesInto(*now->program->audio, frame))) {
				clip_player::KeepTail(*track.node, frame, clip_player::Cut::Edit);
				track.riseFrom = mFrame;
			}
		}
		if (before) {
			for (TrackNode& node : before->tracks)
				node.runtime->node = nullptr;
		}
		for (TrackNode& node : plan->tracks)
			node.runtime->node = &node;
		mPlan = plan;
		if (!before || before->tempo != plan->tempo || before->sampleRate != plan->sampleRate)
			Announce(0);
		if (before)
			mRetired.Push(before);
	}

	void Renderer::Announce(u32 at) {
		mUnsent = {mClock + at, mPlan->tempo->GetBeatAtFrame(mFrame, mPlan->sampleRate), mPlaying, mGeneration, mPlan->serial};
		mHasUnsent = !mJumps.Push(mUnsent);
	}

	void Renderer::SetPosition(f64 beat) {
		mFrame = mPlan->tempo->GetFrame(beat, mPlan->sampleRate);
		mJumped = true;
	}

	void Renderer::PlayLive(TrackID target, const MIDIEvent& event) {
		TrackNode* listener = nullptr;
		for (TrackNode& node : mPlan->tracks) {
			if (event.IsNoteOn() || event.IsNoteOff())
				mSequencer.EndLive(*node.runtime, event.data1, event.frame);
			if (node.track->id == target && !node.runtime->asleep)
				listener = &node;
		}
		if (listener && !event.IsNoteOff())
			mSequencer.PlayLive(*listener->runtime, event);
	}

	void Renderer::TakeCommands() {
		MIDIEvent event;
		while (mInput.Pop(event))
			PlayLive(mInputTrack.load(std::memory_order_relaxed), event);
		RenderCommand command;
		while (mCommands.Pop(command)) {
			switch (command.kind) {
			case RenderCommand::Kind::Play:
				SetPosition(command.beat);
				mGeneration = command.generation;
				mPlaying = true;
				break;
			case RenderCommand::Kind::Stop:
				if (!mPlaying)
					Reset();
				mGeneration = command.generation;
				mPlaying = false;
				break;
			case RenderCommand::Kind::Seek:
				SetPosition(command.beat);
				mGeneration = command.generation;
				break;
			case RenderCommand::Kind::Live:
				PlayLive(command.track, command.event);
				break;
			case RenderCommand::Kind::ReleaseLive:
				for (TrackNode& node : mPlan->tracks)
					mSequencer.ReleaseLive(*node.runtime, 0);
				break;
			}
		}
	}

	void Renderer::Render(f32* left, f32* right) {
		const FlushDenormals guard;
		const Clock::time_point start = Clock::now();
		if (mHasUnsent)
			mHasUnsent = !mJumps.Push(mUnsent);
		if (mPlan) {
			for (TrackNode& node : mPlan->tracks)
				node.runtime->notes.Clear();
		}
		TakePlan();
		if (!mPlan) {
			std::fill_n(left, kBlockFrames, 0.0f);
			std::fill_n(right, kBlockFrames, 0.0f);
			return;
		}
		SwitchTracks();
		TakeCommands();
		Sequence();
		RunControls();
		RunTracks();
		const TrackRuntime& output = *mPlan->tracks[mPlan->output].runtime;
		std::copy_n(output.audio[0], kBlockFrames, left);
		std::copy_n(output.audio[1], kBlockFrames, right);
		if (mPlan->metronome)
			mMetronome.Render(*mPlan, mTimeline, mClock, left, right);
		mClock += kBlockFrames;
		mPublishedClock.store(mClock, std::memory_order_release);
		if (mPlan->offline)
			return;
		const f64 seconds = std::chrono::duration<f64>(Clock::now() - start).count();
		const f32 load = mLoad.load(std::memory_order_relaxed);
		mLoad.store(load + ((f32)(seconds * mPlan->sampleRate / kBlockFrames) - load) * 0.05f, std::memory_order_relaxed);
	}

	void Renderer::Reset() {
		if (!mPlan)
			return;
		for (TrackNode& node : mPlan->tracks) {
			TrackRuntime& track = *node.runtime;
			ResetDevices(node.devices);
			track.notes.Clear();
			track.stream.Forget();
			track.soundingCount = 0;
			track.tailAt = TrackRuntime::kTailFrames;
			if (node.output.line)
				node.output.line->Reset();
		}
	}

	void Renderer::Rest() {
		delete mPending.exchange(nullptr);
		RenderCommand command;
		while (mCommands.Pop(command)) {}
		MIDIEvent event;
		while (mInput.Pop(event)) {}
		Reset();
		mPlaying = false;
		mWasPlaying = false;
		mJumped = false;
		mTimeline.Clear();
		mTimeline.Add({mClock, mFrame, false, false});
	}

	void Renderer::Clear() {
		Rest();
		if (mPlan) {
			for (TrackNode& node : mPlan->tracks)
				node.runtime->node = nullptr;
		}
		delete std::exchange(mPlan, nullptr);
		mExportPool.reset();
		Collect();
	}

	void Renderer::StartOver(std::unique_ptr<RenderPlan> plan) {
		mExportPool = std::make_unique<WorkerPool>(mPool.GetThreadCount(), WorkerPool::Priority::Low);
		Rest();
		Adopt(plan.release());
		Reset();
		for (TrackNode& node : mPlan->tracks) {
			TrackRuntime& track = *node.runtime;
			track.asleep = true;
			ForgetFader(track.fader);
			std::fill(std::begin(track.detectorClock), std::end(track.detectorClock), ~0ull);
			if (node.stretch) {
				for (StretchRuntime::Voice& voice : node.stretch->voices)
					voice.run = {};
			}
			ForgetDevices(node.devices);
		}
		for (ModulatorNode& node : mPlan->modulators) {
			node.runtime->voice.Reset();
			node.runtime->note = false;
		}
		for (ControlSlot& slot : mPlan->slots)
			slot.runtime->lastTick = 0;
	}

	void Renderer::ForgetFader(FaderRuntime& fader) {
		fader.primed = false;
		fader.gated = false;
	}

	void Renderer::ForgetDevices(std::vector<DeviceNode>& nodes) {
		for (DeviceNode& node : nodes) {
			node.runtime->primed = false;
			node.runtime->compared = 0;
			node.runtime->applied.Forget();
			if (!node.rack)
				continue;
			for (ChainNode& chain : node.rack->chains) {
				ForgetFader(chain.runtime->fader);
				ForgetDevices(chain.devices);
			}
		}
	}

	void Renderer::ResetLines(DeviceNode& node) {
		for (const Alignment* alignment : {&node.input, &node.detector, &node.dry}) {
			if (alignment->line)
				alignment->line->Reset();
		}
	}

	void Renderer::ResetDevices(std::vector<DeviceNode>& nodes) {
		for (DeviceNode& node : nodes) {
			ResetLines(node);
			if (node.runtime->processor)
				node.runtime->processor->Reset();
			node.runtime->nextNote = node.notes->GetEnd();
			if (node.made) {
				node.made->stream.Forget();
				node.made->held.reset();
			}
			if (!node.rack)
				continue;
			for (ChainNode& chain : node.rack->chains) {
				ResetDevices(chain.devices);
				if (chain.output.line)
					chain.output.line->Reset();
			}
		}
	}

	void Renderer::SwitchTracks() {
		mStarts = false;
		for (TrackNode& node : mPlan->tracks) {
			TrackRuntime& track = *node.runtime;
			track.woke = track.asleep && node.renders;
			mStarts |= track.woke;
			if (track.woke) {
				track.asleep = false;
			} else if (!track.asleep && !node.renders && !track.fader.gate.IsMoving() && track.fader.gate.GetValue() == 0.0f) {
				track.asleep = true;
				mSequencer.Release(track, 0);
				mSequencer.ReleaseLive(track, 0);
				track.tailAt = TrackRuntime::kTailFrames;
			}
		}
	}

	void Renderer::BeginStretch(u32 at, u32 frames) {
		Stretch stretch;
		stretch.from = mFrame;
		stretch.frames = frames;
		stretch.at = at;
		stretch.playing = mPlaying;
		stretch.turned = mPlaying != mWasPlaying || mJumped;
		stretch.played = mWasPlaying;
		stretch.cut = mPlayedUntil;
		if (stretch.turned) {
			mStarts = true;
			mTimeline.Add({mClock + at, mFrame, mPlaying, mPlaying});
			Announce(at);
		}
		for (TrackNode& node : mPlan->tracks) {
			if (node.runtime->asleep)
				continue;
			if (stretch.turned && mWasPlaying)
				mSequencer.Release(*node.runtime, at);
			if ((stretch.turned || (node.runtime->woke && at == 0)) && mPlaying && mPlan->chaseNotes)
				mSequencer.Chase(node, mFrame, at);
			if (mPlaying)
				mSequencer.Play(node, {mFrame, frames, at});
		}
		mStretches[mStretchCount++] = stretch;
		mWasPlaying = mPlaying;
		mJumped = false;
		if (mPlaying)
			mFrame += frames;
		mPlayedUntil = mFrame;
	}

	void Renderer::Sequence() {
		mStretchCount = 0;
		for (u32 at = 0; at < kBlockFrames;) {
			u32 frames = kBlockFrames - at;
			const bool loops = mPlaying && mPlan->looping && mFrame < mPlan->loopEndFrame;
			if (loops)
				frames = (u32)std::min<i64>(frames, mPlan->loopEndFrame - mFrame);
			BeginStretch(at, frames);
			at += frames;
			if (loops && mFrame == mPlan->loopEndFrame) {
				mFrame = mPlan->loopStartFrame;
				mJumped = true;
			}
		}
		for (TrackNode& node : mPlan->tracks) {
			TrackRuntime& track = *node.runtime;
			track.notes.Sort();
			for (const MIDIEvent& event : track.notes.Get())
				track.stream.Add(mClock + event.frame, event);
		}
	}

	void Renderer::FollowNotes(ModulatorNode& node, u32 until) {
		const std::span<const MIDIEvent> notes = mPlan->tracks[node.track].runtime->notes.Get();
		for (; node.cursor < notes.size() && notes[node.cursor].frame <= until; ++node.cursor) {
			const MIDIEvent& event = notes[node.cursor];
			if (!event.IsNoteOn())
				continue;
			const u64 clock = mClock + event.frame;
			node.runtime->note = true;
			node.runtime->noteBeat = mPlan->tempo->GetBeatAtFrame(mTimeline.At(clock).GetFrame(clock), mPlan->sampleRate);
		}
	}

	void Renderer::RunModulator(ModulatorNode& node, const Tick& tick, u32 frame) {
		FollowNotes(node, frame);
		for (const ModulatorNode::Driven& driven : node.driven)
			node.values[driven.key] = mPlan->slots[driven.slot].value;
		ModulatorVoice::Moment moment;
		moment.playing = tick.playing;
		moment.jumped = tick.jumped;
		moment.note = node.runtime->note;
		moment.noteBeat = node.runtime->noteBeat;
		moment.beat = tick.beat;
		moment.bpm = tick.bpm;
		moment.seconds = kControlFrames / mPlan->sampleRate;
		node.level = node.runtime->voice.Evaluate(node.values, *node.device->GetModulator(), moment);
		node.runtime->note = false;
	}

	void Renderer::RunControls() {
		if (mPlan->steps.empty())
			return;
		for (ModulatorNode& node : mPlan->modulators)
			node.cursor = 0;
		for (u32 k = 0; k < kTicks; ++k) {
			const u64 clock = mClock + k * kControlFrames;
			const TimelineEntry& entry = mTimeline.At(clock);
			Tick& tick = mTicks[k];
			tick.playing = entry.playing;
			tick.beat = mPlan->tempo->GetBeatAtFrame(entry.GetFrame(clock), mPlan->sampleRate);
			tick.bpm = mPlan->tempo->GetBPM(tick.beat);
			tick.jumped = entry.jumped && entry.clock + kControlFrames > clock;
			for (const ControlStep& step : mPlan->steps) {
				if (step.kind == ControlStep::Kind::Modulator) {
					RunModulator(mPlan->modulators[step.modulator], tick, k * kControlFrames);
					continue;
				}
				ControlSlot& slot = mPlan->slots[step.slot];
				if (step.kind == ControlStep::Kind::Curve) {
					slot.value = curves::Evaluate(*step.points, tick.beat);
				} else {
					const f64 position = step.kind == ControlStep::Kind::Target ? mPlan->modulators[step.modulator].level : (step.source >= 0 ? mPlan->slots[step.source].value : step.constant) / kMacroMaximum;
					slot.value = dsp::Lerp(step.minimum, step.maximum, position);
				}
				slot.runtime->Set(GetTick() + k, slot.value);
			}
		}
		for (ModulatorNode& node : mPlan->modulators) {
			FollowNotes(node, kBlockFrames);
			node.runtime->phase.store(node.runtime->voice.GetPhase(), std::memory_order_relaxed);
			node.runtime->level.store(node.level, std::memory_order_relaxed);
		}
		for (const ControlSlot& slot : mPlan->slots)
			slot.runtime->live.store(slot.value, std::memory_order_relaxed);
	}

	f64 Renderer::GetControl(i32 slot, f64 stored, u32 tick, u32 position) const {
		return slot < 0 ? stored : mPlan->slots[slot].runtime->Get(GetTick() + tick, (position + kControlFrames / 2) / kControlFrames);
	}

	void Renderer::RunTracks() {
		const u32 count = (u32)mPlan->tracks.size();
		// warped clips read ahead: all of them at a start, later in bursts that an average misses
		const bool busy = mPlan->offline || mStarts || mBusiest > kBusy;
		if (!busy || mPool.GetThreadCount() == 0 || count < 3) {
			const Clock::time_point start = Clock::now();
			for (u32 i = 0; i < count; ++i)
				RenderTrack(i);
			mWork.store((Clock::now() - start).count(), std::memory_order_relaxed);
		} else {
			ShareTracks();
		}
		const f64 seconds = std::chrono::duration<f64>(Clock::duration(mWork.load(std::memory_order_relaxed))).count();
		mBusiest = std::max((f32)(seconds * mPlan->sampleRate / kBlockFrames), mBusiest * kBusyFall);
	}

	void Renderer::ShareTracks() {
		const u32 count = (u32)mPlan->tracks.size();
		mWork.store(0, std::memory_order_relaxed);
		mPushed.store(0, std::memory_order_relaxed);
		mTaken.store(0, std::memory_order_relaxed);
		for (u32 i = 0; i < count; ++i) {
			mPlan->waiting[i].store(mPlan->tracks[i].dependencies, std::memory_order_relaxed);
			mPlan->ready[i].store(-1, std::memory_order_relaxed);
		}
		for (u32 i = 0; i < count; ++i) {
			if (mPlan->tracks[i].dependencies == 0)
				mPlan->ready[mPushed.fetch_add(1, std::memory_order_relaxed)].store((i32)i, std::memory_order_relaxed);
		}
		WorkerPool& pool = mExportPool ? *mExportPool : mPool;
		pool.Run([](void* context) { static_cast<Renderer*>(context)->Work(); }, this, count - 1);
	}

	void Renderer::Work() {
		for (;;) {
			const u32 number = mTaken.fetch_add(1, std::memory_order_relaxed);
			if (number >= mPlan->tracks.size())
				return;
			i32 index = -1;
			while ((index = mPlan->ready[number].load(std::memory_order_acquire)) < 0)
				_mm_pause();
			const Clock::time_point start = Clock::now();
			RenderTrack((u32)index);
			mWork.fetch_add((Clock::now() - start).count(), std::memory_order_relaxed);
			for (const u32 dependent : mPlan->tracks[index].dependents) {
				if (mPlan->waiting[dependent].fetch_sub(1, std::memory_order_acq_rel) == 1)
					mPlan->ready[mPushed.fetch_add(1, std::memory_order_relaxed)].store((i32)dependent, std::memory_order_release);
			}
		}
	}

	static bool Measure(PeakMeter& meter, const f32* left, const f32* right) {
		f32 peak[2] = {};
		for (u32 i = 0; i < kBlockFrames; ++i) {
			peak[0] = std::max(peak[0], std::abs(left[i]));
			peak[1] = std::max(peak[1], std::abs(right[i]));
		}
		meter.Add(peak[0], peak[1]);
		return peak[0] > 0.0f || peak[1] > 0.0f;
	}

	void Renderer::RenderTrack(u32 index) {
		TrackNode& node = mPlan->tracks[index];
		TrackRuntime& track = *node.runtime;
		if (track.asleep) {
			track.silent = true;
			return;
		}
		if (!track.running.GoesOn(&track, mClock) && node.output.line)
			node.output.line->Reset();
		f32* left = track.audio[0];
		f32* right = track.audio[1];
		std::fill_n(left, kBlockFrames, 0.0f);
		std::fill_n(right, kBlockFrames, 0.0f);
		for (const u32 input : node.inputs) {
			const TrackRuntime& child = *mPlan->tracks[input].runtime;
			if (child.silent)
				continue;
			for (u32 i = 0; i < kBlockFrames; ++i) {
				left[i] += child.audio[0][i];
				right[i] += child.audio[1][i];
			}
		}
		for (u32 i = 0; i < mStretchCount; ++i) {
			const Stretch& stretch = mStretches[i];
			if (stretch.turned) {
				if (stretch.played)
					clip_player::KeepTail(node, stretch.cut, clip_player::Cut::Jump);
				track.riseFrom = stretch.from;
			}
			if (stretch.playing)
				clip_player::Play(node, stretch.from, stretch.frames, left + stretch.at, right + stretch.at);
			clip_player::PlayTail(track, stretch.frames, left + stretch.at, right + stretch.at);
		}

		RunDevices(node.devices, index, left, right);
		RunFader(node.fader, track.fader, left, right);
		if (node.detected) {
			const u32 half = (mClock / kBlockFrames) & 1;
			for (u32 i = 0; i < kBlockFrames; ++i)
				track.detector[half][i] = (left[i] + right[i]) * 0.5f;
			track.detectorClock[half] = mClock;
		}
		if (node.output.line)
			node.output.line->Process(left, right, kBlockFrames, node.output.frames);
		RunGate(track.fader, node.fader.open && node.renders, left, right);
		track.silent = !Measure(track.meter, left, right);
	}

	void Renderer::RunFader(const FaderNode& node, FaderRuntime& fader, f32* left, f32* right) const {
		const bool driven = node.volumeSlot >= 0 || node.panSlot >= 0;
		const u32 step = driven ? kControlFrames : kBlockFrames;
		for (u32 at = 0; at < kBlockFrames; at += step) {
			const u32 tick = at / kControlFrames;
			const f32 gain = dsp::FaderGain(GetControl(node.volumeSlot, node.volumeDb, tick, node.position), kMinVolumeDb);
			const f32 pan = (f32)std::clamp(GetControl(node.panSlot, node.pan, tick, node.position), -1.0, 1.0);
			const f32 wanted[2] = {gain * std::min(1.0f - pan, 1.0f), gain * std::min(1.0f + pan, 1.0f)};
			dsp::Ramp* const ramps[2] = {&fader.left, &fader.right};
			f32* const audio[2] = {left + at, right + at};
			for (u32 channel = 0; channel < 2; ++channel) {
				dsp::Ramp& ramp = *ramps[channel];
				if (fader.primed)
					ramp.Aim(wanted[channel], step);
				else
					ramp.Snap(wanted[channel]);
				if (ramp.IsMoving()) {
					for (u32 i = 0; i < step; ++i)
						audio[channel][i] *= ramp.Next();
				} else if (ramp.GetTarget() != 1.0f) {
					for (u32 i = 0; i < step; ++i)
						audio[channel][i] *= ramp.GetTarget();
				}
			}
			fader.primed = true;
		}
	}

	void Renderer::RunGate(FaderRuntime& fader, bool open, f32* left, f32* right) {
		const f32 target = open ? 1.0f : 0.0f;
		if (fader.gated)
			fader.gate.Aim(target, kSwitchFrames);
		else
			fader.gate.Snap(target);
		fader.gated = true;
		if (!fader.gate.IsMoving() && target == 1.0f)
			return;
		for (u32 i = 0; i < kBlockFrames; ++i) {
			const f32 level = fader.gate.Next();
			left[i] *= level;
			right[i] *= level;
		}
	}

	void Renderer::RunDevices(std::vector<DeviceNode>& nodes, u32 track, f32* left, f32* right) {
		for (DeviceNode& node : nodes)
			RunDevice(node, track, left, right);
	}

	void Renderer::RunDevice(DeviceNode& node, u32 track, f32* left, f32* right) {
		DeviceRuntime& device = *node.runtime;
		if (!device.lines.GoesOn(mPlan->tracks[track].runtime.get(), mClock))
			ResetLines(node);
		if (node.input.line)
			node.input.line->Process(left, right, kBlockFrames, node.input.frames);
		if (!device.processor && !node.rack)
			return;

		const bool on = node.device->enabled;
		if (device.primed)
			device.active.Aim(on ? 1.0f : 0.0f, kSwitchFrames);
		else
			device.active.Snap(on ? 1.0f : 0.0f);
		device.primed = true;
		const bool fades = device.active.IsMoving();
		f32 dry[2][kBlockFrames];
		if (node.dry.line || fades || !on) {
			std::copy_n(left, kBlockFrames, dry[0]);
			std::copy_n(right, kBlockFrames, dry[1]);
			if (node.dry.line)
				node.dry.line->Process(dry[0], dry[1], kBlockFrames, node.dry.frames);
		}
		if (node.rack && (on || fades))
			RunRack(*node.rack, track, left, right);
		else if (on || fades)
			RunProcessor(node, track, left, right);
		if (fades) {
			for (u32 i = 0; i < kBlockFrames; ++i) {
				const f32 level = device.active.Next();
				left[i] = dry[0][i] + (left[i] - dry[0][i]) * level;
				right[i] = dry[1][i] + (right[i] - dry[1][i]) * level;
			}
		} else if (!on) {
			std::copy_n(dry[0], kBlockFrames, left);
			std::copy_n(dry[1], kBlockFrames, right);
		}
	}

	void Renderer::ResetProcessor(DeviceNode& node) const {
		node.runtime->processor->Reset();
		if (node.made)
			node.made->Release(mClock);
	}

	void Renderer::CollectNotes(DeviceNode& node) {
		DeviceRuntime& device = *node.runtime;
		if (!device.running.GoesOn(node.notes, mClock)) {
			ResetProcessor(node);
			device.nextNote = node.notes->Find(mClock - node.noteFrames);
		}
		device.notes.Clear();
		if (!node.notes->Read(device.nextNote, mClock, kBlockFrames, node.noteFrames, device.notes))
			ResetProcessor(node);
	}

	void Renderer::CollectEvents(DeviceNode& node) {
		DeviceRuntime& device = *node.runtime;
		node.events.clear();
		if (device.compared != mPlan->serial) {
			device.compared = mPlan->serial;
			for (const DeviceNode::Value& value : node.values) {
				if (device.applied.Get(value.index) != value.value) {
					device.applied.Set(value.index, value.value);
					node.events.push_back({0, value.key, value.value});
				}
			}
		}
		for (u32 tick = 0; tick < kTicks; ++tick) {
			for (const DeviceNode::Driven& driven : node.driven) {
				const f64 value = GetControl(driven.slot, 0.0, tick, node.position);
				if (device.applied.Get(driven.index) != value) {
					device.applied.Set(driven.index, value);
					node.events.push_back({tick * kControlFrames, driven.key, value});
				}
			}
		}
	}

	PlayState Renderer::MakePlayState(const TimelineEntry& entry, u64 clock, bool jumped) const {
		PlayState play;
		play.playing = entry.playing;
		play.jumped = jumped;
		play.frame = entry.GetFrame(clock);
		play.beat = mPlan->tempo->GetBeatAtFrame(play.frame, mPlan->sampleRate);
		play.bpm = mPlan->tempo->GetBPM(play.beat);
		play.signature = mPlan->project->signature;
		play.looping = mPlan->looping;
		play.loopStart = mPlan->loopStart;
		play.loopEnd = mPlan->loopEnd;
		play.clock = clock;
		play.sampleRate = mPlan->sampleRate;
		play.offline = mPlan->offline;
		return play;
	}

	void Renderer::RunProcessor(DeviceNode& node, u32 track, f32* left, f32* right) {
		CollectNotes(node);
		CollectEvents(node);
		Processor& processor = *node.runtime->processor;
		ProcessContext context;
		context.latency = node.latency;
		context.made = node.made ? &node.made->part : nullptr;
		f32 detector[kBlockFrames] = {};
		if (node.source >= 0) {
			const bool late = node.source >= (i32)track;
			const TrackRuntime& source = *mPlan->tracks[node.source].runtime;
			const u32 half = (mClock / kBlockFrames + late) & 1;
			if (source.detectorClock[half] == mClock - (late ? kBlockFrames : 0))
				std::copy_n(source.detector[half], kBlockFrames, detector);
			if (node.detector.line)
				node.detector.line->Process(detector, nullptr, kBlockFrames, node.detector.frames);
		}
		const u64 clock = mClock - node.position;
		mTimeline.ForEach(clock, kBlockFrames, [&](const TimelineEntry& entry, u32 from, u32 to) {
			const auto cut = [&]<typename Event>(std::span<Event> events) {
				const auto isEarlier = [](const Event& event, u32 frame) { return event.frame < frame; };
				const auto first = std::lower_bound(events.begin(), events.end(), from, isEarlier);
				const auto last = std::lower_bound(first, events.end(), to, isEarlier);
				for (auto event = first; event != last; ++event)
					event->frame -= from;
				return std::span<const Event>(first, last);
			};
			context.left = left + from;
			context.right = right + from;
			context.frames = to - from;
			context.detector = node.source >= 0 ? detector + from : nullptr;
			context.notes = cut(node.runtime->notes.Edit());
			context.params = cut(std::span(node.events));
			context.play = MakePlayState(entry, clock + from, entry.jumped && entry.clock == clock + from);
			processor.Process(context);
			if (node.made)
				node.made->Flush(mClock + from);
		});
		if (context.forgot) {
			node.runtime->applied.Forget();
			node.runtime->compared = 0;
		}
		if (!node.device->GetPlugin())
			return;
		f32 sum = 0.0f;
		for (u32 i = 0; i < kBlockFrames; ++i)
			sum += left[i] * 0.0f + right[i] * 0.0f;
		if (sum == 0.0f)
			return;
		std::fill_n(left, kBlockFrames, 0.0f);
		std::fill_n(right, kBlockFrames, 0.0f);
		ResetProcessor(node);
		mFaults.fetch_add(1, std::memory_order_relaxed);
	}

	void Renderer::RunRack(RackNode& rack, u32 track, f32* left, f32* right) {
		if (rack.chains.empty())
			return;
		f32 input[2][kBlockFrames];
		std::copy_n(left, kBlockFrames, input[0]);
		std::copy_n(right, kBlockFrames, input[1]);
		std::fill_n(left, kBlockFrames, 0.0f);
		std::fill_n(right, kBlockFrames, 0.0f);
		for (ChainNode& node : rack.chains) {
			ChainRuntime& chain = *node.runtime;
			const bool open = node.fader.open;
			if (!open && (!chain.fader.gated || (!chain.fader.gate.IsMoving() && chain.fader.gate.GetValue() == 0.0f))) {
				chain.fader.gated = true;
				chain.fader.gate.Snap(0.0f);
				continue;
			}
			if (!chain.running.GoesOn(&chain, mClock) && node.output.line)
				node.output.line->Reset();
			std::copy_n(input[0], kBlockFrames, chain.audio[0]);
			std::copy_n(input[1], kBlockFrames, chain.audio[1]);
			RunDevices(node.devices, track, chain.audio[0], chain.audio[1]);
			RunFader(node.fader, chain.fader, chain.audio[0], chain.audio[1]);
			if (node.output.line)
				node.output.line->Process(chain.audio[0], chain.audio[1], kBlockFrames, node.output.frames);
			RunGate(chain.fader, open, chain.audio[0], chain.audio[1]);
			Measure(chain.meter, chain.audio[0], chain.audio[1]);
			for (u32 i = 0; i < kBlockFrames; ++i) {
				left[i] += chain.audio[0][i];
				right[i] += chain.audio[1][i];
			}
		}
	}
}
