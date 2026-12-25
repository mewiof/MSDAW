#include "Engine/AudioEngine.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace daw {
	namespace {
		constexpr u32 kFadeFrames = 256;
		constexpr u32 kTrimUpdates = 60;

		constexpr i64 kGoneNanoseconds = 200'000'000;
		constexpr i64 kQuietNanoseconds = 60'000'000;

		i64 GetNanoseconds() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

		u32 GetHelperCount() {
			return std::clamp(std::thread::hardware_concurrency() / 2, 1u, 9u) - 1;
		}
	}

	AudioEngine::AudioEngine(PlanCompiler::Sources sources) : AudioEngine(std::move(sources), GetHelperCount()) {}

	AudioEngine::AudioEngine(PlanCompiler::Sources sources, u32 threads) : mCompiler(std::move(sources)), mRenderer(threads) {
		mOutput.Snap(1.0f);
	}

	AudioEngine::~AudioEngine() {
		// before mRenderer
		mExporter.reset();
	}

	void AudioEngine::Compile() {
		std::unique_ptr<RenderPlan> plan = mCompiler.Compile(mProject, mOptions);
		mLatency = plan->latency;
		if (mTempos.empty() || mTempos.back().second != plan->tempo)
			mTempos.push_back({plan->serial, plan->tempo});
		mRenderer.Submit(std::move(plan));
	}

	void AudioEngine::Update(const Ref<Project>& project, f64 seconds) {
		mSeconds = seconds;
		SendWaiting();
		mRenderer.Collect();
		mPreview.Collect();
		if (mExporter)
			return;
		if (project != mProject || mStale) {
			mProject = project;
			mStale = false;
			Compile();
		}
		if (++mUpdates % kTrimUpdates == 0)
			mCompiler.Trim();

		Jump jump;
		while (mRenderer.TakeJump(jump)) {
			while (mTempos.size() > 1 && mTempos[1].first <= jump.serial)
				mTempos.pop_front();
			mPlayhead.Add(jump, mTempos.front().second);
		}
		mPlayhead.Update(mRenderer.GetClock() - mReady.load(std::memory_order_relaxed), mLatency + mOutputLatency, seconds, mSampleRate);
	}

	void AudioEngine::Send(const RenderCommand& command) {
		if (mExporter)
			return;
		mWaiting.push_back(command);
		SendWaiting();
	}

	void AudioEngine::SendWaiting() {
		while (!mWaiting.empty() && mRenderer.Send(mWaiting.front()))
			mWaiting.pop_front();
	}

	void AudioEngine::SendTransport(RenderCommand::Kind kind, f64 beat) {
		RenderCommand command;
		command.kind = kind;
		command.generation = ++mGeneration;
		command.beat = beat;
		Send(command);
		mBeat = beat;
	}

	void AudioEngine::Play(f64 beat) {
		ClearOverrides();
		beat = std::max(beat, 0.0);
		SendTransport(RenderCommand::Kind::Play, beat);
		if (!mPlaying)
			mStarted = mGeneration;
		mPlaying = true;
	}

	void AudioEngine::Stop(f64 beat) {
		mPlaying = false;
		SendTransport(RenderCommand::Kind::Stop, std::max(beat, 0.0));
		SendTransport(RenderCommand::Kind::Seek, std::max(beat, 0.0));
	}

	void AudioEngine::Seek(f64 beat) {
		SendTransport(RenderCommand::Kind::Seek, std::max(beat, 0.0));
	}

	f64 AudioEngine::GetBeatAt(f64 seconds) const {
		if (!mPlaying)
			return mBeat;
		const Playhead::Place place = mPlayhead.Get(seconds);
		if (!place.playing || (i32)(place.generation - mStarted) < 0)
			return mBeat;
		return place.beat;
	}

	void AudioEngine::SetLoop(bool on, f64 start, f64 end) {
		if (mOptions.looping == on && mOptions.loopStart == start && mOptions.loopEnd == end)
			return;
		mOptions.looping = on;
		mOptions.loopStart = start;
		mOptions.loopEnd = end;
		mStale = true;
	}

	void AudioEngine::SetMetronome(bool on) {
		mStale |= mOptions.metronome != on;
		mOptions.metronome = on;
	}

	void AudioEngine::SetChaseNotes(bool on) {
		mStale |= mOptions.chaseNotes != on;
		mOptions.chaseNotes = on;
	}

	void AudioEngine::Override(const ParamRef& param) {
		mStale |= mOptions.overridden.insert(param).second;
	}

	void AudioEngine::ClearOverrides() {
		mStale |= !mOptions.overridden.empty();
		mOptions.overridden.clear();
	}

	std::optional<f64> AudioEngine::GetDriven(const ParamRef& param) const {
		const ControlRuntime* control = mCompiler.FindControl(param);
		return control ? std::optional(control->live.load(std::memory_order_relaxed)) : std::nullopt;
	}

	std::optional<f64> AudioEngine::GetApplied(DeviceID device, u32 index) const {
		const DeviceRuntime* runtime = mCompiler.FindDevice(device);
		return runtime && index < runtime->applied.GetCount() ? std::optional(runtime->applied.Get(index)) : std::nullopt;
	}

	void AudioEngine::SetApplied(DeviceID device, u32 index, f64 value) {
		DeviceRuntime* runtime = mCompiler.FindDevice(device);
		if (runtime && index < runtime->applied.GetCount())
			runtime->applied.Set(index, value);
	}

	void AudioEngine::NoteOn(TrackID track, u8 pitch, u8 velocity) {
		SendController(track, MIDIEvent::NoteOn(0, pitch, velocity, -1));
	}

	void AudioEngine::NoteOff(u8 pitch) {
		SendController({}, MIDIEvent::NoteOff(0, pitch, -1));
	}

	void AudioEngine::SendController(TrackID track, const MIDIEvent& event) {
		RenderCommand command;
		command.kind = RenderCommand::Kind::Live;
		command.track = track;
		command.event = event;
		Send(command);
	}

	void AudioEngine::PlayInput(const MIDIEvent& event) {
		const std::lock_guard lock(mInputMutex);
		if (!mHeld.load())
			(void)mRenderer.PlayInput(event);
	}

	void AudioEngine::ReleaseNotes() {
		RenderCommand command;
		command.kind = RenderCommand::Kind::ReleaseLive;
		Send(command);
	}

	std::array<f32, 2> AudioEngine::TakePeak(TrackID track) {
		TrackRuntime* runtime = mCompiler.FindTrack(track);
		return runtime ? runtime->meter.Take() : std::array<f32, 2>{};
	}

	std::array<f32, 2> AudioEngine::TakePeak(ChainID chain) {
		ChainRuntime* runtime = mCompiler.FindChain(chain);
		return runtime ? runtime->meter.Take() : std::array<f32, 2>{};
	}

	void AudioEngine::Hold() {
		mWantsQuiet.store(true, std::memory_order_relaxed);
		const i64 start = GetNanoseconds();
		const bool heard = start - mAsked.load(std::memory_order_relaxed) < kGoneNanoseconds;
		while (heard && !mIsQuiet.load(std::memory_order_acquire) && GetNanoseconds() - start < kQuietNanoseconds)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		{
			const std::lock_guard lock(mInputMutex);
			mHeld.store(true);
		}
		while (mInside.load())
			std::this_thread::yield();
	}

	void AudioEngine::Release() {
		mReady.store(0, std::memory_order_relaxed);
		mWantsQuiet.store(false, std::memory_order_relaxed);
		mHeld.store(false);
	}

	void AudioEngine::Clear() {
		mPreview.Stop();
		ClearOverrides();
		Hold();
		mWaiting.clear();
		mRenderer.Clear();
		mProject = nullptr;
		mStale = true;
		mCompiler.Trim();
		Release();
		Stop(0.0);
	}

	void AudioEngine::Prepare(f64 sampleRate, bool offline) {
		if (mCompiler.GetSources().prepare)
			mCompiler.GetSources().prepare(sampleRate, offline);
		if (sampleRate != mCompiler.GetSampleRate())
			mCompiler.SetSampleRate(sampleRate);
	}

	void AudioEngine::SetSampleRate(f64 sampleRate) {
		if (sampleRate == mSampleRate)
			return;
		mSampleRate = sampleRate;
		if (mExporter)
			return;
		Hold();
		Prepare(sampleRate, false);
		if (mProject)
			Compile();
		Release();
	}

	void AudioEngine::Render(f32* left, f32* right, u32 frames) {
		mInside.store(true);
		mAsked.store(GetNanoseconds(), std::memory_order_relaxed);
		if (mHeld.load()) {
			mInside.store(false, std::memory_order_release);
			std::fill_n(left, frames, 0.0f);
			std::fill_n(right, frames, 0.0f);
			return;
		}
		for (u32 at = 0; at < frames;) {
			u32 ready = mReady.load(std::memory_order_relaxed);
			if (ready == 0) {
				mRenderer.Render(mBlock[0], mBlock[1]);
				ready = kBlockFrames;
			}
			const u32 count = std::min(ready, frames - at);
			std::copy_n(mBlock[0] + kBlockFrames - ready, count, left + at);
			std::copy_n(mBlock[1] + kBlockFrames - ready, count, right + at);
			mReady.store(ready - count, std::memory_order_relaxed);
			at += count;
		}
		mPreview.Render(left, right, frames);
		mOutput.Aim(mWantsQuiet.load(std::memory_order_relaxed) ? 0.0f : 1.0f, kFadeFrames);
		for (u32 i = 0; i < frames; ++i) {
			const f32 level = mOutput.Next();
			left[i] = std::clamp(left[i] * level, -1.0f, 1.0f);
			right[i] = std::clamp(right[i] * level, -1.0f, 1.0f);
		}
		mIsQuiet.store(mOutput.GetTarget() == 0.0f && !mOutput.IsMoving(), std::memory_order_release);
		mInside.store(false, std::memory_order_release);
	}

	void AudioEngine::StartExport(Exporter::Settings settings, TrackID scope) {
		if (mExporter)
			return;
		mPreview.Stop();
		Stop(mBeat);
		Hold();
		mWaiting.clear();
		Prepare(settings.sampleRate > 0.0 ? settings.sampleRate : mSampleRate, true);
		PlanOptions options;
		options.offline = true;
		options.scope = scope;
		options.chaseNotes = mOptions.chaseNotes;
		if (settings.tail > 0.0)
			options.end = settings.end;
		mExporter = std::make_unique<Exporter>(mRenderer, mCompiler.Compile(mProject, options), std::move(settings));
		mExporter->Start();
	}

	Status AudioEngine::FinishExport() {
		if (!mExporter)
			return {};
		mExporter->Cancel();
		while (!mExporter->IsDone())
			mExporter->Wait(std::chrono::milliseconds(100));
		const Status result = mExporter->GetResult();
		mExporter.reset();
		mRenderer.Clear();
		if (!mOffline)
			Prepare(mSampleRate, false);
		Stop(mBeat);
		mStale = true;
		Release();
		return result;
	}
}
