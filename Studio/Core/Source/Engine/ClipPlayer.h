#pragma once

#include "Base/Types.h"
#include "Engine/Plan.h"

namespace daw::clip_player {
	void Play(const TrackNode& node, i64 from, u32 frames, f32* left, f32* right);

	enum class Cut : u8 {
		Jump,
		Edit
	};
	void KeepTail(const TrackNode& node, i64 at, Cut cut);
	void PlayTail(TrackRuntime& runtime, u32 frames, f32* left, f32* right);

	const LaneClip* FindAudio(const std::vector<LaneClip>& lane, i64 frame);
}
