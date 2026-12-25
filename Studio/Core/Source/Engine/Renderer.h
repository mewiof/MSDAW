#pragma once

#include "Base/Queue.h"
#include "Engine/Metronome.h"
#include "Engine/Plan.h"
#include "Engine/Sequencer.h"
#include "Engine/Timeline.h"
#include "Engine/WorkerPool.h"

#include <array>
#include <atomic>
#include <chrono>
#include <memory>

namespace daw {
	struct RenderCommand {
		enum class Kind : u8 {
			Play,
			Stop,
			Seek,
			Live,
			ReleaseLive
		};
		Kind kind = Kind::Stop;
		u32 generation = 0;
		f64 beat = 0.0;
		TrackID track;
		MIDIEvent event;
	};

	struct Jump {
		u64 clock = 0;
		f64 beat = 0.0;
		bool playing = false;
		u32 generation = 0;
		u64 serial = 0;
	};

	class Renderer {
	public:
		explicit Renderer(u32 threads = 0);
		~Renderer();
		Renderer(const Renderer&) = delete;
		Renderer& operator=(const Renderer&) = delete;

		void Submit(std::unique_ptr<RenderPlan> plan);
		bool Send(const RenderCommand& command) { return mCommands.Push(command); }
		void SetInputTrack(TrackID track) { mInputTrack.store(track, std::memory_order_relaxed); }
		bool PlayInput(const MIDIEvent& event) { return mInput.Push(event); }
		void Collect();
		bool TakeJump(Jump& out) { return mJumps.Pop(out); }
		u64 GetClock() const { return mPublishedClock.load(std::memory_order_acquire); }
		f32 GetLoad() const { return mLoad.load(std::memory_order_relaxed); }
		u32 GetFaults() const { return mFaults.load(std::memory_order_relaxed); }

		void Render(f32* left, f32* right);
		void Clear();
		void StartOver(std::unique_ptr<RenderPlan> plan);
	private:
		using Clock = std::chrono::steady_clock;

		struct Tick {
			f64 beat = 0.0;
			f64 bpm = 120.0;
			bool playing = false;
			bool jumped = false;
		};
		struct Stretch {
			i64 from = 0;
			u32 frames = 0;
			u32 at = 0;
			bool playing = false;
			bool turned = false;
			bool played = false;
			i64 cut = 0;
		};
		static constexpr u32 kTicks = kBlockFrames / kControlFrames;

		void Reset();
		void Rest();
		void TakePlan();
		bool FadeOutMissing(const RenderPlan& next);
		void Adopt(RenderPlan* plan);
		void TakeCommands();
		void SetPosition(f64 beat);
		void PlayLive(TrackID target, const MIDIEvent& event);
		void Announce(u32 at);

		void Sequence();
		void SwitchTracks();
		void BeginStretch(u32 at, u32 frames);

		void RunControls();
		void RunModulator(ModulatorNode& node, const Tick& tick, u32 frame);
		void FollowNotes(ModulatorNode& node, u32 until);

		void RunTracks();
		void ShareTracks();
		void Work();
		void RenderTrack(u32 index);
		void RunDevices(std::vector<DeviceNode>& nodes, u32 track, f32* left, f32* right, bool starts);
		void RunDevice(DeviceNode& node, u32 track, f32* left, f32* right, bool starts);
		void RunProcessor(DeviceNode& node, u32 track, f32* left, f32* right);
		void ResetProcessor(DeviceNode& node) const;
		void CollectNotes(DeviceNode& node);
		void CollectEvents(DeviceNode& node);
		void RunRack(RackNode& rack, u32 track, f32* left, f32* right, bool starts);
		void RunFader(const FaderNode& node, FaderRuntime& fader, f32* left, f32* right, bool starts) const;
		static void RunGate(FaderRuntime& fader, bool open, f32* left, f32* right, bool starts);
		f64 GetControl(i32 slot, f64 stored, u32 tick, u32 position) const;
		static void ResetDevices(std::vector<DeviceNode>& nodes);
		static void ForgetValues(std::vector<DeviceNode>& nodes);
		PlayState MakePlayState(const TimelineEntry& entry, u64 clock, bool jumped) const;
		u64 GetTick() const { return mClock / kControlFrames; }

		std::atomic<RenderPlan*> mPending{nullptr};
		RingQueue<RenderPlan*, 64> mRetired;
		RingQueue<RenderCommand, 1024> mCommands;
		RingQueue<MIDIEvent, 1024> mInput;
		std::atomic<TrackID> mInputTrack{TrackID()};
		RingQueue<Jump, 256> mJumps;
		std::atomic<u64> mPublishedClock{0};
		std::atomic<f32> mLoad{0.0f};
		std::atomic<u32> mFaults{0};

		RenderPlan* mPlan = nullptr;
		RenderPlan* mNext = nullptr;
		u32 mGeneration = 0;
		Jump mUnsent;
		bool mHasUnsent = false;
		// not 0 (latency gets subtracted)
		u64 mClock = 1ull << 32;
		Timeline mTimeline;
		Sequencer mSequencer;
		Metronome mMetronome;
		bool mPlaying = false;
		bool mJumped = false;
		i64 mFrame = 0;
		bool mWasPlaying = false;
		i64 mPlayedUntil = 0;
		std::array<Tick, kTicks> mTicks;
		std::array<Stretch, 16> mStretches;
		u32 mStretchCount = 0;
		bool mStarts = false;

		std::atomic<u32> mPushed{0};
		std::atomic<u32> mTaken{0};
		std::atomic<Clock::rep> mWork{0};
		f32 mBusiest = 0.0f;
		WorkerPool mPool;
		std::unique_ptr<WorkerPool> mExportPool;
	};
}
