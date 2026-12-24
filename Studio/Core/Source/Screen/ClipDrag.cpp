#include "Screen/ClipDrag.h"

#include "Time/Grid.h"

#include <algorithm>
#include <cmath>

namespace daw {
	ClipDrag::ClipDrag(const Project& project, const std::vector<ClipID>& clips, ClipID grabbed) {
		for (const ClipID id : clips) {
			const ClipPlace place = find::ClipByID(project, id);
			if (!place)
				continue;
			mItems.push_back({id, place.track->id, place.track->id, place.clip->start});
			mStarts.push_back(place.clip->start);
			if (id == grabbed) {
				mTrack = place.track->id;
				mStart = place.clip->start;
			}
		}
	}

	void ClipDrag::MoveTo(const Project& project, const LaneLayout& lanes, f64 beats, f64 step, TrackID over) {
		if (mItems.empty())
			return;
		const f64 earliest = *std::ranges::min_element(mStarts);
		mBeats = std::max(screen::SnapEdge(mStart, beats, step), -earliest);

		const std::vector<TrackID> order = edits::GetLanes(project);
		const auto indexOf = [&](TrackID track) { return (i64)(std::ranges::find(order, track) - order.begin()); };
		const i64 count = (i64)order.size();
		const i64 distance = indexOf(over) - indexOf(mTrack);
		const bool fits = indexOf(over) < count && std::ranges::all_of(mItems, [&](const Item& item) {
			const i64 lane = indexOf(item.source) + distance;
			return lane >= 0 && lane < count && lanes.Find(order[(usize)lane]) && edits::AcceptsClips(*find::TrackByID(project, order[(usize)lane]));
		});
		if (fits)
			mLanes = distance;
		for (usize i = 0; i < mItems.size(); ++i) {
			const i64 lane = indexOf(mItems[i].source) + mLanes;
			if (lane >= 0 && lane < count)
				mItems[i].track = order[(usize)lane];
			mItems[i].start = mStarts[i] + mBeats;
		}
	}

	edits::ClipIDs ClipDrag::Drop(Draft& draft, bool copy) const {
		edits::ClipIDs landed;
		if (copy) {
			edits::ClipIDs clips;
			f64 earliest = mItems.empty() ? 0.0 : mItems.front().start;
			for (const Item& item : mItems) {
				clips.push_back(item.clip);
				earliest = std::min(earliest, item.start);
			}
			const std::vector<TrackID> order = edits::GetLanes(draft.Get());
			const auto top = std::ranges::find_if(order, [&](TrackID track) { return std::ranges::find(mItems, track, &Item::track) != mItems.end(); });
			if (top != order.end())
				landed = edits::PasteClips(draft, edits::CopyClips(draft.Get(), clips), *top, earliest);
			return landed;
		}
		std::vector<edits::ClipMove> moves;
		for (const Item& item : mItems) {
			moves.push_back({item.clip, item.track, item.start});
			landed.push_back(item.clip);
		}
		edits::MoveClips(draft, moves);
		return landed;
	}

	f64 screen::SnapEdge(f64 edge, f64 beats, f64 step) {
		return step > 0.0 ? std::round((edge + beats) / step) * step - edge : beats;
	}

	void screen::ResizeClips(Draft& draft, const edits::ClipIDs& clips, ClipID grabbed, bool left, f64 beats, f64 step) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		const auto edgeOf = [&](const Clip& clip) { return left ? clip.start : clips::GetEnd(clip, tempo); };
		const ClipPlace place = find::ClipByID(draft.Get(), grabbed);
		if (!place)
			return;
		const f64 distance = SnapEdge(edgeOf(*place.clip), beats, step);
		std::vector<std::pair<ClipID, f64>> edges;
		for (const ClipID id : clips) {
			if (const ClipPlace other = find::ClipByID(draft.Get(), id))
				edges.push_back({id, edgeOf(*other.clip) + distance});
		}
		for (const auto& [id, beat] : edges) {
			if (left)
				edits::ResizeClipLeft(draft, id, beat, step);
			else
				edits::ResizeClipRight(draft, id, beat, step);
		}
	}
}
