#pragma once

#include "Screen/LaneLayout.h"

namespace daw {
	class LaneSpace {
	public:
		struct Metrics : LaneMetrics {
			f64 ruler = 34.0;
			f64 master = 52.0;
			f64 footer = 10.0;
			f64 spare = 60.0;
		};

		LaneSpace() = default;
		explicit LaneSpace(const Metrics& metrics) : mMetrics(metrics) {}

		void Update(const Project& project, ProjectView& view, f64 height);

		const LaneLayout& GetLanes() const { return mLanes; }
		const Lane& GetMaster() const { return mMaster; }
		f64 GetTop() const { return mMetrics.ruler; }
		f64 GetBottom() const { return mBottom; }
		f64 GetY(const Lane& lane) const { return lane.track == mMaster.track ? mBottom : mMetrics.ruler + lane.top - mScroll; }
		const Lane* At(f64 y) const;
		const Lane* Find(TrackID track) const { return track == mMaster.track ? &mMaster : mLanes.Find(track); }

		void Scroll(ProjectView& view, f64 distance);
		void Reveal(ProjectView& view, TrackID track);
		f64 GetRange() const;
	private:
		Metrics mMetrics;
		LaneLayout mLanes;
		Lane mMaster;
		f64 mBottom = 0.0;
		f64 mScroll = 0.0;
	};
}
