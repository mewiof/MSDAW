#pragma once

#include "Base/Status.h"
#include "Model/Clip.h"

#include <string>
#include <string_view>
#include <vector>

namespace daw {
	struct MIDIFile {
		struct Track {
			std::string name;
			std::vector<Note> notes;
		};
		std::vector<Track> tracks;
		f64 bpm = 0.0;

		f64 GetLength() const;
	};

	Status ReadMIDIFile(std::string_view data, MIDIFile& out);
	std::vector<Note> MergeTracks(const MIDIFile& file);

	std::string WriteMIDIFile(const std::vector<Note>& notes, const std::string& name, f64 bpm);
}
