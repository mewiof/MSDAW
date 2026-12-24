#include "Screen/LaneSpace.h"

#include <algorithm>

namespace daw {
	void LaneSpace::Update(const Project& project, ProjectView& view, f64 height) {
		mLanes = LaneLayout(project, view, mMetrics);
		mMaster = {};
		mMaster.track = project.master->id;
		mMaster.height = mMetrics.master;
		if (const auto look = view.tracks.find(project.master->id); look != view.tracks.end() && look->second.automation)
			mMaster.automation = mMetrics.automation;
		mBottom = std::max(height - mMetrics.footer - mMaster.GetBottom(), mMetrics.ruler);
		Scroll(view, 0.0);
	}

	const Lane* LaneSpace::At(f64 y) const {
		if (y < mMetrics.ruler)
			return nullptr;
		if (y >= mBottom)
			return y < mBottom + mMaster.GetBottom() ? &mMaster : nullptr;
		return mLanes.At(y - mMetrics.ruler + mScroll);
	}

	f64 LaneSpace::GetRange() const {
		return std::max(mLanes.GetHeight() + mMetrics.spare - (mBottom - mMetrics.ruler), 0.0);
	}

	void LaneSpace::Scroll(ProjectView& view, f64 distance) {
		view.scrollY = std::clamp(view.scrollY + distance, 0.0, GetRange());
		mScroll = view.scrollY;
	}

	void LaneSpace::Reveal(ProjectView& view, TrackID track) {
		const Lane* lane = mLanes.Find(track);
		if (!lane)
			return;
		const f64 shown = mBottom - mMetrics.ruler;
		if (lane->top < mScroll)
			Scroll(view, lane->top - mScroll);
		else if (lane->GetBottom() > mScroll + shown)
			Scroll(view, std::min(lane->GetBottom() - shown, lane->top) - mScroll);
	}
}
