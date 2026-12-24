#include "Engine/ClipPlayer.h"

#include <algorithm>

namespace daw::clip_player {
	namespace {
		constexpr u32 kEditFrames = 64;
		constexpr u32 kJumpRise = 16;
		constexpr u32 kRampFrames = 32;
	}

	struct Rise {
		i64 from = 0;
		u32 frames = 0;
	};

	static StretchRuntime::Voice& TakeVoice(StretchRuntime& runtime, ClipID run) {
		for (u32 i = 0; i < runtime.voices.size(); ++i) {
			if (runtime.voices[i].run == run) {
				runtime.last = i;
				return runtime.voices[i];
			}
		}
		runtime.last = 1 - runtime.last;
		StretchRuntime::Voice& voice = runtime.voices[runtime.last];
		voice.run = run;
		voice.stretcher.Restart();
		return voice;
	}

	static void Read(const TrackNode& node, const LaneClip& clip, i64 from, u32 frames, f32* left, f32* right) {
		const AudioProgram& audio = *clip.program->audio;
		const dsp::StretchSource source = audio.GetSource();
		if (audio.stretched) {
			TakeVoice(*node.stretch, clip.run).stretcher.Render(source, audio.stretch, *clip.map, from, frames, left, right);
			return;
		}
		if (clip.map->IsLinear()) {
			source.Read(clip.map->GetPosition((f64)from), clip.map->GetSpeed((f64)from), left, right, frames);
			return;
		}
		for (u32 at = 0; at < frames; at += kRampFrames) {
			const u32 count = std::min(kRampFrames, frames - at);
			const f64 begin = clip.map->GetPosition((f64)(from + at));
			const f64 end = clip.map->GetPosition((f64)(from + at + count));
			source.Read(begin, (end - begin) / count, left + at, right + at, count);
		}
	}

	static void PlayClip(const TrackNode& node, const LaneClip& clip, i64 from, u32 frames, const Rise& rise, f32* left, f32* right) {
		f32 audio[2][kBlockFrames];
		Read(node, clip, from, frames, audio[0], audio[1]);
		const AudioProgram& program = *clip.program->audio;
		const i64 to = from + frames;
		const bool plain = from >= clip.program->start + program.fadeIn && to <= clip.program->end - program.fadeOut && from >= clip.start + clip.edgeIn && to <= clip.end - clip.edgeOut && rise.frames == 0;
		if (plain) {
			for (u32 i = 0; i < frames; ++i) {
				left[i] += audio[0][i] * program.gain;
				right[i] += audio[1][i] * program.gain;
			}
			return;
		}
		const auto fade = [](i64 at, i64 length) { return length > 0 ? std::clamp((f32)at / (f32)length, 0.0f, 1.0f) : 1.0f; };
		for (u32 i = 0; i < frames; ++i) {
			const i64 at = from + i;
			f32 level = program.gain;
			level *= fade(at - clip.program->start, program.fadeIn);
			level *= fade(clip.program->end - at, program.fadeOut);
			level *= fade(at - clip.start + 1, clip.edgeIn);
			level *= fade(clip.end - at, clip.edgeOut);
			if (clip.start < rise.from)
				level *= fade(at - rise.from + 1, rise.frames);
			left[i] += audio[0][i] * level;
			right[i] += audio[1][i] * level;
		}
	}

	template <typename Visit>
	static void ForEachAudio(const std::vector<LaneClip>& lane, i64 from, i64 to, Visit&& visit) {
		auto clip = std::upper_bound(lane.begin(), lane.end(), from, [](i64 frame, const LaneClip& entry) { return frame < entry.end; });
		for (; clip != lane.end() && clip->start < to; ++clip) {
			if (clip->program->audio)
				visit(*clip, std::max(from, clip->start), std::min(to, clip->end));
		}
	}

	const LaneClip* FindAudio(const std::vector<LaneClip>& lane, i64 frame) {
		const LaneClip* found = nullptr;
		ForEachAudio(lane, frame, frame + 1, [&](const LaneClip& clip, i64, i64) { found = &clip; });
		return found;
	}

	void Play(const TrackNode& node, i64 from, u32 frames, f32* left, f32* right) {
		TrackRuntime& runtime = *node.runtime;
		const Rise rise = {runtime.riseFrom, from < runtime.riseFrom + runtime.riseFrames ? runtime.riseFrames : 0};
		ForEachAudio(node.lane, from, from + frames, [&](const LaneClip& clip, i64 begin, i64 end) {
			if (end > begin)
				PlayClip(node, clip, begin, (u32)(end - begin), rise, left + (begin - from), right + (begin - from));
		});
	}

	void KeepTail(const TrackNode& node, i64 at, Cut cut) {
		TrackRuntime& runtime = *node.runtime;
		const u32 frames = cut == Cut::Jump ? TrackRuntime::kTailFrames : kEditFrames;
		f32 audio[2][TrackRuntime::kTailFrames] = {};
		ForEachAudio(node.lane, at, at + frames, [&](const LaneClip& clip, i64 begin, i64 end) {
			if (clip.start < at && end > begin)
				PlayClip(node, clip, begin, (u32)(end - begin), {}, audio[0], audio[1]);
		});
		PlayTail(runtime, TrackRuntime::kTailFrames, audio[0], audio[1]);
		for (u32 channel = 0; channel < 2; ++channel) {
			for (u32 i = 0; i < TrackRuntime::kTailFrames; ++i)
				runtime.tail[channel][i] = audio[channel][i] * std::max(1.0f - (f32)(i + 1) / (f32)frames, 0.0f);
		}
		runtime.tailAt = 0;
		runtime.riseFrames = cut == Cut::Jump ? kJumpRise : kEditFrames;
	}

	void PlayTail(TrackRuntime& runtime, u32 frames, f32* left, f32* right) {
		const u32 count = std::min(frames, TrackRuntime::kTailFrames - runtime.tailAt);
		for (u32 i = 0; i < count; ++i) {
			left[i] += runtime.tail[0][runtime.tailAt + i];
			right[i] += runtime.tail[1][runtime.tailAt + i];
		}
		runtime.tailAt += count;
	}
}
