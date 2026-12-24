#pragma once

#include "Edit/Draft.h"

#include <string>
#include <vector>

namespace daw::edits {
	using TrackIDs = std::vector<TrackID>;

	Color GetTrackColor(usize index);

	TrackIDs GetTopLevel(const Project& project, const TrackIDs& ids);

	TrackID AddTrack(Draft& draft, TrackID after = {}, std::string name = {});

	void RemoveTracks(Draft& draft, const TrackIDs& ids);

	enum class DropSide : u8 {
		Before,
		After,
		Inside
	};
	bool MoveTracks(Draft& draft, const TrackIDs& ids, TrackID target, DropSide side);

	TrackID GroupTracks(Draft& draft, const TrackIDs& ids);
	void UngroupTrack(Draft& draft, TrackID group);

	TrackIDs DuplicateTracks(Draft& draft, const TrackIDs& ids);

	void SetTrackName(Draft& draft, TrackID id, std::string name);
	void SetTrackColor(Draft& draft, const TrackIDs& ids, Color color);
	void SetMute(Draft& draft, const TrackIDs& ids, bool mute);
	void SetSolo(Draft& draft, const TrackIDs& ids, bool solo, bool exclusive);
}
