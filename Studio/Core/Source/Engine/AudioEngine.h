#pragma once

#include "Base/Status.h"
#include "Base/Types.h"
#include "Engine/Exporter.h"
#include "Engine/PlanCompiler.h"
#include "Engine/Playhead.h"
#include "Engine/Preview.h"
#include "Engine/Renderer.h"

#include <array>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>

namespace daw {
	class AudioEngine {
	public:
		explicit AudioEngine(PlanCompiler::Sources sources);
		AudioEngine(PlanCompiler::Sources sources, u32 threads);
		~AudioEngine();

		void Update(const Ref<Project>& project, f64 seconds);
		void Refresh() { mStale = true; }

		void Play(f64 beat);
		void Stop(f64 beat);
		void Seek(f64 beat);
		bool IsPlaying() const { return mPlaying; }
		f64 GetBeat() const { return GetBeatAt(mSeconds); }
		f64 GetBeatAt(f64 seconds) const;
		void SetLoop(bool on, f64 start, f64 end);
		void SetMetronome(bool on);
		void SetChaseNotes(bool on);

		void Override(const ParamRef& param);
		bool IsOverridden(const ParamRef& param) const { return mOptions.overridden.contains(param); }
		bool HasOverrides() const { return !mOptions.overridden.empty(); }
		void ClearOverrides();
		std::optional<f64> GetDriven(const ParamRef& param) const;
		ParamDriver GetDriver(const ParamRef& param) const { return mCompiler.GetDriver(param); }
		std::optional<f64> GetApplied(DeviceID device, u32 index) const;
		void SetApplied(DeviceID device, u32 index, f64 value);

		void NoteOn(TrackID track, u8 pitch, u8 velocity);
		void NoteOff(u8 pitch);
		void SendController(TrackID track, const MIDIEvent& event);
		void ReleaseNotes();
		void PlayInput(const MIDIEvent& event);
		void SetInputTrack(TrackID track) { mRenderer.SetInputTrack(track); }

		std::array<f32, 2> TakePeak(TrackID track);
		std::array<f32, 2> TakePeak(ChainID chain);
		const PlanCompiler& GetRuntime() const { return mCompiler; }
		f32 GetLoad() const { return mRenderer.GetLoad(); }
		u32 GetFaults() const { return mRenderer.GetFaults(); }
		u32 GetLatency() const { return mLatency; }

		Preview& GetPreview() { return mPreview; }
		void PlayPreview(Ref<Sample> sample) { mPreview.Play(std::move(sample), mSampleRate); }

		f64 GetSampleRate() const { return mSampleRate; }
		void SetSampleRate(f64 sampleRate);
		void SetOutputLatency(u32 frames) { mOutputLatency = frames; }

		void Hold();
		void Release();

		void Clear();

		void SetOffline(bool offline) { mOffline = offline; }
		void StartExport(Exporter::Settings settings, TrackID scope = {});
		Exporter* GetExport() const { return mExporter.get(); }
		Status FinishExport();

		void Render(f32* left, f32* right, u32 frames);
	private:
		void Send(const RenderCommand& command);
		void SendWaiting();
		void SendTransport(RenderCommand::Kind kind, f64 beat);
		void Compile();
		void Prepare(f64 sampleRate, bool offline);

		PlanCompiler mCompiler;
		Renderer mRenderer;
		Preview mPreview;
		std::unique_ptr<Exporter> mExporter;

		Ref<Project> mProject;
		PlanOptions mOptions;
		f64 mSampleRate = 48000.0;
		bool mOffline = false;
		bool mStale = true;
		u32 mLatency = 0;
		u32 mOutputLatency = 0;
		f64 mSeconds = 0.0;
		u32 mUpdates = 0;

		std::deque<RenderCommand> mWaiting;
		bool mPlaying = false;
		f64 mBeat = 0.0;
		u32 mGeneration = 0;
		u32 mStarted = 0;
		Playhead mPlayhead;
		std::deque<std::pair<u64, std::shared_ptr<const TempoMap>>> mTempos;

		std::mutex mInputMutex;
		std::atomic<bool> mHeld{false};
		std::atomic<bool> mInside{false};
		std::atomic<bool> mWantsQuiet{false};
		std::atomic<bool> mIsQuiet{false};
		std::atomic<i64> mAsked{0};

		f32 mBlock[2][kBlockFrames] = {};
		std::atomic<u32> mReady{0};
		dsp::Ramp mOutput;
	};
}
