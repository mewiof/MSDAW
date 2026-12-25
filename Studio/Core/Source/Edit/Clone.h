#pragma once

#include "Edit/Draft.h"

#include <vector>

namespace daw::edits {
	std::vector<Ref<Device>> CloneDevices(const std::vector<Ref<Device>>& devices, Draft* draft = nullptr);

	struct ClipCopies {
		std::vector<Ref<Clip>> clips;
		std::vector<Ref<Sequence>> sequences;
	};
	ClipCopies CloneClips(Draft& draft, const std::vector<Ref<Clip>>& clips, const std::vector<Ref<Sequence>>& sequences);

	struct TrackCopies {
		std::vector<Ref<Track>> tracks;
		std::vector<Ref<Sequence>> sequences;
	};
	TrackCopies CloneTracks(Draft& draft, const std::vector<TrackID>& ids);

	void AddSequences(Draft& draft, const std::vector<Ref<Sequence>>& sequences);

	// plugin states copied (for other threads)
	Ref<Project> Freeze(const Ref<Project>& project);
}
