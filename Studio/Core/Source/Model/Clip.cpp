#include "Model/Clip.h"

#include <algorithm>
#include <cmath>

namespace daw {
	f64 AudioClip::GetPitchRatio() const {
		return std::pow(2.0, (semitones + cents / 100.0) / 12.0);
	}

	namespace clips {
		void SortNotes(std::vector<Note>& notes) {
			std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
		}

		static f64 GetBeatsPerFileSecond(const AudioClip& audio) {
			const f64 beats = std::max(audio.warp.bpm, 1.0) / 60.0;
			return audio.IsStretched() ? beats : beats / audio.GetPitchRatio();
		}

		f64 GetFileSeconds(const AudioClip& audio, const TempoMap& tempo, f64 fromBeat, f64 toBeat) {
			if (audio.warp.enabled)
				return (toBeat - fromBeat) / GetBeatsPerFileSecond(audio);
			return (tempo.GetSeconds(toBeat) - tempo.GetSeconds(fromBeat)) * audio.GetPitchRatio();
		}

		f64 GetBeatAfter(const AudioClip& audio, const TempoMap& tempo, f64 fromBeat, f64 fileSeconds) {
			if (audio.warp.enabled)
				return fromBeat + fileSeconds * GetBeatsPerFileSecond(audio);
			return tempo.GetBeat(tempo.GetSeconds(fromBeat) + fileSeconds / audio.GetPitchRatio());
		}

		f64 GetLength(const Clip& clip, const TempoMap& tempo) {
			if (const MIDIClip* midi = clip.GetMIDI())
				return std::max(midi->length, kMinLength);
			const AudioClip& audio = *clip.GetAudio();
			return std::max(GetBeatAfter(audio, tempo, clip.start, audio.length) - clip.start, kMinLength);
		}

		f64 GetEnd(const Clip& clip, const TempoMap& tempo) {
			return clip.start + GetLength(clip, tempo);
		}
	}
}
