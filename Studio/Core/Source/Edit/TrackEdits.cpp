#include "Edit/TrackEdits.h"

#include "Edit/Clone.h"
#include "Edit/DeviceEdits.h"

#include <algorithm>
#include <array>

namespace daw::edits {
	Color GetTrackColor(usize index) {
		static constexpr std::array<Color, 12> kColors = {
			Color::RGB(198, 120, 86), Color::RGB(210, 168, 84), Color::RGB(150, 176, 100), Color::RGB(96, 176, 150),
			Color::RGB(98, 154, 200), Color::RGB(140, 138, 208), Color::RGB(180, 128, 196), Color::RGB(206, 118, 156),
			Color::RGB(170, 170, 178), Color::RGB(200, 146, 110), Color::RGB(120, 184, 176), Color::RGB(196, 176, 120)};
		return kColors[index % kColors.size()];
	}

	static usize CountTracks(const Project& project) {
		usize count = 0;
		find::ForEachTrack(project.tracks, [&](const Track&, u32) { ++count; });
		return count;
	}

	static bool Contains(const TrackIDs& ids, TrackID id) {
		return std::find(ids.begin(), ids.end(), id) != ids.end();
	}

	static void CollectTopLevel(const std::vector<Ref<Track>>& tracks, const TrackIDs& ids, TrackIDs& out) {
		for (const Ref<Track>& track : tracks) {
			if (Contains(ids, track->id))
				out.push_back(track->id);
			else
				CollectTopLevel(track->children, ids, out);
		}
	}

	TrackIDs GetTopLevel(const Project& project, const TrackIDs& ids) {
		TrackIDs result;
		CollectTopLevel(project.tracks, ids, result);
		return result;
	}

	static void InsertAfter(Draft& draft, TrackID after, const Ref<Track>& track) {
		if (const Draft::TrackSlot slot = draft.EditTrackSlot(after))
			slot.siblings->insert(slot.siblings->begin() + (i64)slot.index + 1, track);
		else
			draft.EditProject().tracks.push_back(track);
	}

	TrackID AddTrack(Draft& draft, TrackID after, std::string name) {
		const usize count = CountTracks(draft.Get());
		auto track = std::make_shared<Track>();
		track->id = TrackID::New();
		track->name = name.empty() ? "Track " + std::to_string(count + 1) : std::move(name);
		track->color = GetTrackColor(count);
		InsertAfter(draft, after, track);
		return track->id;
	}

	static TrackIDs FindParents(const Project& project, const TrackIDs& ids) {
		TrackIDs parents;
		for (const TrackID id : ids) {
			if (const Track* parent = find::ParentOf(project, id))
				parents.push_back(parent->id);
		}
		return parents;
	}

	static void RemoveEmptied(Draft& draft, const TrackIDs& groups) {
		bool removed = false;
		for (TrackID id : groups) {
			// can empty the group around it
			for (const Track* group = find::TrackByID(draft.Get(), id); group && group->children.empty(); group = find::TrackByID(draft.Get(), id)) {
				const Track* parent = find::ParentOf(draft.Get(), id);
				const TrackID around = parent ? parent->id : TrackID();
				const Draft::TrackSlot slot = draft.EditTrackSlot(id);
				slot.siblings->erase(slot.siblings->begin() + (i64)slot.index);
				removed = true;
				id = around;
			}
		}
		if (removed)
			PruneReferences(draft);
	}

	static std::vector<Ref<Track>> TakeTracks(Draft& draft, const TrackIDs& ids) {
		std::vector<Ref<Track>> taken;
		for (const TrackID id : GetTopLevel(draft.Get(), ids)) {
			const Draft::TrackSlot slot = draft.EditTrackSlot(id);
			taken.push_back((*slot.siblings)[slot.index]);
			slot.siblings->erase(slot.siblings->begin() + (i64)slot.index);
		}
		return taken;
	}

	void RemoveTracks(Draft& draft, const TrackIDs& ids) {
		if (!TakeTracks(draft, ids).empty())
			PruneReferences(draft);
	}

	bool MoveTracks(Draft& draft, const TrackIDs& ids, TrackID target, DropSide side) {
		const TrackIDs moving = GetTopLevel(draft.Get(), ids);
		const Track* to = find::TrackByID(draft.Get(), target);
		if (moving.empty() || !to || to->IsMaster() || (side == DropSide::Inside && !to->IsGroup()))
			return false;
		for (const TrackID id : moving) {
			if (find::IsInside(*find::TrackByID(draft.Get(), id), target))
				return false;
		}
		const TrackIDs sources = FindParents(draft.Get(), moving);
		const std::vector<Ref<Track>> taken = TakeTracks(draft, moving);
		if (side == DropSide::Inside) {
			std::vector<Ref<Track>>& children = draft.EditTrack(target)->children;
			children.insert(children.end(), taken.begin(), taken.end());
		} else {
			const Draft::TrackSlot slot = draft.EditTrackSlot(target);
			slot.siblings->insert(slot.siblings->begin() + (i64)slot.index + (side == DropSide::After), taken.begin(), taken.end());
		}
		RemoveEmptied(draft, sources);
		return true;
	}

	TrackID GroupTracks(Draft& draft, const TrackIDs& ids) {
		const TrackIDs top = GetTopLevel(draft.Get(), ids);
		if (top.empty())
			return {};
		auto group = std::make_shared<Track>();
		group->id = TrackID::New();
		group->kind = TrackKind::Group;
		group->name = "Group";
		group->color = GetTrackColor(CountTracks(draft.Get()));
		const TrackID id = group->id;
		const TrackIDs sources = FindParents(draft.Get(), top);
		const Draft::TrackSlot slot = draft.EditTrackSlot(top.front());
		slot.siblings->insert(slot.siblings->begin() + (i64)slot.index, group);
		group = nullptr;
		draft.EditTrack(id)->children = TakeTracks(draft, top);
		RemoveEmptied(draft, sources);
		return id;
	}

	void UngroupTrack(Draft& draft, TrackID group) {
		const Track* track = find::TrackByID(draft.Get(), group);
		if (!track || !track->IsGroup())
			return;
		const std::vector<Ref<Track>> children = track->children;
		const Draft::TrackSlot slot = draft.EditTrackSlot(group);
		slot.siblings->erase(slot.siblings->begin() + (i64)slot.index);
		slot.siblings->insert(slot.siblings->begin() + (i64)slot.index, children.begin(), children.end());
		PruneReferences(draft);
	}

	TrackIDs DuplicateTracks(Draft& draft, const TrackIDs& ids) {
		const TrackIDs top = GetTopLevel(draft.Get(), ids);
		if (top.empty())
			return {};
		const TrackCopies copies = CloneTracks(draft.Get(), top);
		AddSequences(draft, copies.sequences);
		TrackIDs result;
		TrackID after = top.back();
		for (const Ref<Track>& track : copies.tracks) {
			InsertAfter(draft, after, track);
			after = track->id;
			result.push_back(track->id);
		}
		return result;
	}

	void SetTrackName(Draft& draft, TrackID id, std::string name) {
		if (Track* track = draft.EditTrack(id))
			track->name = std::move(name);
	}

	void SetTrackColor(Draft& draft, const TrackIDs& ids, Color color) {
		for (const TrackID id : ids) {
			if (Track* track = draft.EditTrack(id))
				track->color = color;
		}
	}

	void SetMute(Draft& draft, const TrackIDs& ids, bool mute) {
		for (const TrackID id : ids) {
			if (Track* track = draft.EditTrack(id))
				track->mixer.mute = mute;
		}
	}

	void SetSolo(Draft& draft, const TrackIDs& ids, bool solo, bool exclusive) {
		TrackIDs ending;
		if (exclusive) {
			find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) {
				if (track.mixer.solo && !Contains(ids, track.id))
					ending.push_back(track.id);
			});
		}
		for (const TrackID id : ending)
			draft.EditTrack(id)->mixer.solo = false;
		for (const TrackID id : ids) {
			if (Track* track = draft.EditTrack(id))
				track->mixer.solo = solo;
		}
	}
}
