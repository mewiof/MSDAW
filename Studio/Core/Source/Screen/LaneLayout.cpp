#include "Screen/LaneLayout.h"

#include <algorithm>

namespace daw {
	LaneLayout::LaneLayout(const Project& project, const ProjectView& view, const LaneMetrics& metrics) {
		const auto add = [&](const auto& self, const std::vector<Ref<Track>>& tracks, u32 depth) -> void {
			for (const Ref<Track>& track : tracks) {
				const auto found = view.tracks.find(track->id);
				const TrackView look = found == view.tracks.end() ? TrackView() : found->second;
				Lane lane;
				lane.track = track->id;
				lane.depth = depth;
				lane.group = track->IsGroup();
				lane.top = GetHeight();
				const bool small = look.folded && !lane.group;
				lane.height = small ? metrics.folded : look.height > 0.0f ? (f64)look.height : metrics.track;
				lane.automation = look.automation && !small ? metrics.automation : 0.0;
				mLanes.push_back(lane);
				if (!(look.folded && lane.group))
					self(self, track->children, depth + 1);
			}
		};
		add(add, project.tracks, 0);
	}

	const Lane* LaneLayout::At(f64 y) const {
		const auto lane = std::upper_bound(mLanes.begin(), mLanes.end(), y, [](f64 at, const Lane& other) { return at < other.GetBottom(); });
		return y < 0.0 || lane == mLanes.end() ? nullptr : &*lane;
	}

	const Lane* LaneLayout::Nearest(f64 y) const {
		if (mLanes.empty())
			return nullptr;
		const Lane* lane = At(y);
		return lane ? lane : y < 0.0 ? &mLanes.front() : &mLanes.back();
	}

	const Lane* LaneLayout::Find(TrackID track) const {
		const auto lane = std::ranges::find(mLanes, track, &Lane::track);
		return lane == mLanes.end() ? nullptr : &*lane;
	}

	const Lane* LaneLayout::FindShown(const Project& project, TrackID track) const {
		const Lane* lane = Find(track);
		for (const Track* parent = find::ParentOf(project, track); !lane && parent; parent = find::ParentOf(project, parent->id))
			lane = Find(parent->id);
		return lane;
	}

	ParamRef screen::GetShownParam(const Project& project, const ProjectView& view, TrackID track) {
		if (const auto look = view.tracks.find(track); look != view.tracks.end() && look->second.shown.owner) {
			const Track* host = find::TrackByID(project, track);
			if (host && find::HasOwner(*host, look->second.shown.owner))
				return look->second.shown;
		}
		return {track, (ParamKey)MixerParam::Volume, "Volume"};
	}

	bool screen::IsShown(const Project& project, const ProjectView& view, const ParamRef& param) {
		const Track* track = find::TrackOfOwner(project, param.owner);
		const auto look = track ? view.tracks.find(track->id) : view.tracks.end();
		return look != view.tracks.end() && look->second.automation && GetShownParam(project, view, track->id) == param;
	}

	std::vector<ClipID> screen::FindClips(const Project& project, const LaneLayout& lanes, TrackID from, TrackID to, f64 start, f64 end) {
		const Lane* first = lanes.FindShown(project, from);
		const Lane* last = lanes.FindShown(project, to);
		if (!first || !last)
			return {};
		if (first > last)
			std::swap(first, last);
		if (start > end)
			std::swap(start, end);
		const TempoMap tempo = MakeTempoMap(project);
		std::vector<ClipID> found;
		for (const Lane* lane = first; lane <= last; ++lane) {
			const Track* track = find::TrackByID(project, lane->track);
			if (!track)
				continue;
			for (const Ref<Clip>& clip : track->clips) {
				if (clip->start < end - curves::kBeatEpsilon && clips::GetEnd(*clip, tempo) > start + curves::kBeatEpsilon)
					found.push_back(clip->id);
			}
		}
		return found;
	}
}
