#pragma once

#include "Base/Types.h"
#include "Engine/Plan.h"

namespace daw::clip_player {
	void Play(const TrackNode& node, i64 from, u32 frames, f32* left, f32* right);
	void PlayTail(TrackRuntime& runtime, u32 frames, f32* left, f32* right);

	void Start(TrackRuntime& runtime);
	void Jump(const TrackNode& node, i64 from);
	void TakeOver(const TrackNode& before, i64 from, const TrackNode& node, i64 to);
}
