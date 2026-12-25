#include "Screen/ClipDrag.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace daw {
	ClipDrag::ClipDrag(const Project& project, const std::vector<ClipID>& clips, ClipID grabbed) : mEarliest(INFINITY) {
		const std::unordered_set<ClipID> chosen(clips.begin(), clips.end());
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips) {
				if (!chosen.contains(clip->id))
					continue;
				mItems.push_back({clip->id, track.id, track.id, clip->start, clip});
				mEarliest = std::min(mEarliest, clip->start);
				if (mSources.empty() || mSources.back() != track.id)
					mSources.push_back(track.id);
				if (clip->id == grabbed) {
					mTrack = track.id;
					mStart = clip->start;
				}
			}
		});
	}

	void ClipDrag::MoveTo(const Project& project, const LaneLayout& lanes, f64 beats, f64 step, TrackID over) {
		if (mItems.empty())
			return;
		mBeats = std::max(screen::SnapEdge(mStart, beats, step), -mEarliest);

		const std::vector<TrackID> order = edits::GetLanes(project);
		const auto indexOf = [&](TrackID track) { return (i64)(std::ranges::find(order, track) - order.begin()); };
		const auto shift = [&](TrackID source, i64 distance) {
			const i64 lane = indexOf(source) + distance;
			return lane >= 0 && lane < (i64)order.size() ? order[(usize)lane] : TrackID();
		};
		const i64 distance = indexOf(over) - indexOf(mTrack);
		// 0 always fits (a carried clip can be on a hidden track)
		const bool fits = distance == 0 || std::ranges::all_of(mSources, [&](TrackID source) {
			const TrackID target = shift(source, distance);
			return lanes.Find(target) && edits::AcceptsClips(*find::TrackByID(project, target));
		});
		if (fits)
			mLanes = distance;
		for (Item& item : mItems) {
			if (const TrackID track = shift(item.source, mLanes))
				item.track = track;
			item.start = item.original->start + mBeats;
		}
	}

	edits::ClipIDs ClipDrag::Drop(Draft& draft, bool copy) const {
		edits::ClipIDs clips;
		std::vector<edits::ClipMove> moves;
		for (const Item& item : mItems) {
			clips.push_back(item.clip);
			moves.push_back({item.clip, item.track, item.start});
		}
		if (copy && !mItems.empty())
			return edits::PasteClips(draft, edits::CopyClips(draft.Get(), clips), mItems.front().track, mEarliest + mBeats);
		edits::MoveClips(draft, moves);
		return clips;
	}

	f64 screen::SnapEdge(f64 edge, f64 beats, f64 step) {
		return step > 0.0 ? std::round((edge + beats) / step) * step - edge : beats;
	}

	void screen::ResizeClips(Draft& draft, const edits::ClipIDs& clips, ClipID grabbed, bool left, f64 beats, f64 step) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		if (const ClipPlace place = find::ClipByID(draft.Get(), grabbed))
			edits::ResizeClips(draft, tempo, clips, left, SnapEdge(left ? place.clip->start : clips::GetEnd(*place.clip, tempo), beats, step), step);
	}
}
