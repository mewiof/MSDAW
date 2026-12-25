#pragma once

#include "Edit/ClipEdits.h"
#include "Screen/LaneLayout.h"

#include <vector>

namespace daw {
	class ClipDrag {
	public:
		ClipDrag() = default;
		ClipDrag(const Project& project, const std::vector<ClipID>& clips, ClipID grabbed);

		void MoveTo(const Project& project, const LaneLayout& lanes, f64 beats, f64 step, TrackID over);

		struct Item {
			ClipID clip;
			TrackID source;
			TrackID track;
			f64 start = 0.0;
			Ref<Clip> original;
		};
		const std::vector<Item>& GetItems() const { return mItems; }
		bool HasMoved() const { return mBeats != 0.0 || mLanes != 0; }

		edits::ClipIDs Drop(Draft& draft, bool copy) const;
	private:
		std::vector<Item> mItems;
		std::vector<TrackID> mSources;
		TrackID mTrack;
		f64 mStart = 0.0;
		f64 mEarliest = 0.0;
		f64 mBeats = 0.0;
		i64 mLanes = 0;
	};

	namespace screen {
		f64 SnapEdge(f64 edge, f64 beats, f64 step);
		void ResizeClips(Draft& draft, const edits::ClipIDs& clips, ClipID grabbed, bool left, f64 beats, f64 step);
	}
}
