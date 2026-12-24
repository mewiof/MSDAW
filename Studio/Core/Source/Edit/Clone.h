#pragma once

#include "Edit/Draft.h"

#include <vector>

namespace daw::edits {
	std::vector<Ref<Device>> CloneDevices(const std::vector<Ref<Device>>& devices);

	struct ClipCopies {
		std::vector<Ref<Clip>> clips;
		std::vector<Ref<Sequence>> sequences;
	};
	ClipCopies CloneClips(const std::vector<Ref<Clip>>& clips, const std::vector<Ref<Sequence>>& sequences);

	struct TrackCopies {
		std::vector<Ref<Track>> tracks;
		std::vector<Ref<Sequence>> sequences;
	};
	TrackCopies CloneTracks(const Project& project, const std::vector<TrackID>& ids);

	void AddSequences(Draft& draft, const std::vector<Ref<Sequence>>& sequences);
}
