#pragma once

#include "Edit/Draft.h"

#include <vector>

namespace daw::edits {
	inline constexpr f64 kShortestTaken = 1.0 / 32.0;

	// notes in song beats, from = where playing began
	ClipID InsertTake(Draft& draft, TrackID track, const std::vector<Note>& notes, f64 from);
}
