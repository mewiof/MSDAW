#pragma once

#include "Base/ID.h"
#include "Base/Types.h"
#include "Time/TempoMap.h"

#include <string>
#include <variant>
#include <vector>

namespace daw {
	struct Note {
		NoteID id;
		f64 start = 0.0;
		f64 duration = 1.0;
		u8 pitch = 60;
		u8 velocity = 100;

		f64 GetEnd() const { return start + duration; }
	};

	struct Sequence {
		SequenceID id;
		std::vector<Note> notes;
	};

	struct MIDIClip {
		SequenceID sequence;
		f64 length = 4.0;
		f64 offset = 0.0;
	};

	enum class WarpMode : u8 {
		Beats,
		Tones,
		Texture,
		RePitch,
		Complex,
		ComplexPro
	};

	struct Warp {
		bool enabled = false;
		WarpMode mode = WarpMode::Beats;
		f64 bpm = 120.0;
		f32 envelope = 0.5f;
		f32 grainMs = 80.0f;
		f32 fluctuation = 0.0f;
		f32 formants = 1.0f;

		bool operator==(const Warp&) const = default;
	};

	struct AudioClip {
		std::string path;
		f64 offset = 0.0;
		f64 length = 0.0;
		f64 fileLength = 0.0;
		bool reversed = false;
		Warp warp;
		f64 semitones = 0.0;
		f64 cents = 0.0;
		f32 gainDb = 0.0f;
		f64 fadeIn = 0.0;
		f64 fadeOut = 0.0;

		f64 GetPitchRatio() const;
		bool IsStretched() const { return warp.enabled && warp.mode != WarpMode::RePitch; }
	};

	struct Clip {
		ClipID id;
		std::string name;
		f64 start = 0.0;
		bool enabled = true;
		std::variant<MIDIClip, AudioClip> content;

		const MIDIClip* GetMIDI() const { return std::get_if<MIDIClip>(&content); }
		MIDIClip* GetMIDI() { return std::get_if<MIDIClip>(&content); }
		const AudioClip* GetAudio() const { return std::get_if<AudioClip>(&content); }
		AudioClip* GetAudio() { return std::get_if<AudioClip>(&content); }
	};

	namespace clips {
		inline constexpr f64 kMinLength = 1.0 / 64.0;

		void SortNotes(std::vector<Note>& notes);

		f64 GetLength(const Clip& clip, const TempoMap& tempo);
		f64 GetEnd(const Clip& clip, const TempoMap& tempo);

		f64 GetFileSeconds(const AudioClip& audio, const TempoMap& tempo, f64 fromBeat, f64 toBeat);
		f64 GetBeatAfter(const AudioClip& audio, const TempoMap& tempo, f64 fromBeat, f64 fileSeconds);
	}
}
