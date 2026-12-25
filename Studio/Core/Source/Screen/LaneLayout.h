#pragma once

#include "Model/Project.h"
#include "Model/View.h"

#include <vector>

namespace daw {
	struct Lane {
		TrackID track;
		u32 depth = 0;
		bool group = false;
		f64 top = 0.0;
		f64 height = 0.0;
		f64 automation = 0.0;

		f64 GetBottom() const { return top + height + automation; }
	};

	struct LaneMetrics {
		f64 track = 80.0;
		f64 folded = 22.0;
		f64 automation = 64.0;
	};

	class LaneLayout {
	public:
		LaneLayout() = default;
		LaneLayout(const Project& project, const ProjectView& view, const LaneMetrics& metrics);

		const std::vector<Lane>& Get() const { return mLanes; }
		f64 GetHeight() const { return mLanes.empty() ? 0.0 : mLanes.back().GetBottom(); }
		const Lane* At(f64 y) const;
		const Lane* Find(TrackID track) const;
		const Lane* FindShown(const Project& project, TrackID track) const;
		const Lane* Nearest(f64 y) const;
	private:
		std::vector<Lane> mLanes;
	};

	namespace screen {
		ParamRef GetShownParam(const Project& project, const ProjectView& view, TrackID track);
		bool IsShown(const Project& project, const ProjectView& view, const ParamRef& param);

		std::vector<ClipID> FindClips(const Project& project, const LaneLayout& lanes, TrackID from, TrackID to, f64 start, f64 end);
	}
}
