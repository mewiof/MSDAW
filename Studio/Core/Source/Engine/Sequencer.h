#pragma once

#include "Base/Types.h"
#include "Engine/Plan.h"

namespace daw {
	class Sequencer {
	public:
		struct Stretch {
			i64 from = 0;
			u32 frames = 0;
			u32 at = 0;
		};

		void Play(const TrackNode& node, const Stretch& stretch);
		void Chase(const TrackNode& node, i64 frame, u32 at);
		void Release(TrackRuntime& track, u32 at);
		void Reconcile(const TrackNode& node, i64 frame);

		void PlayLive(TrackRuntime& track, const MIDIEvent& event);
		void EndLive(TrackRuntime& track, u8 pitch, u32 at);
		void ReleaseLive(TrackRuntime& track, u32 at);
	private:
		void Start(TrackRuntime& track, const SoundingNote& note, u8 velocity, u32 at);
		static void End(TrackRuntime& track, u32 index, u32 at);

		i32 mNextTag = 0;
	};
}
