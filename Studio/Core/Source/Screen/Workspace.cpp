#include "Screen/Workspace.h"

#include "Edit/CurveEdits.h"
#include "Edit/DeviceEdits.h"

#include <algorithm>
#include <unordered_set>

namespace daw {
	void Workspace::SelectTrack(TrackID track) {
		if (track != tracks.GetFocus())
			devices.Clear();
		tracks.Select(track);
	}

	void Workspace::SelectClips(const Project& project, std::vector<ClipID> ids, ClipID focus) {
		const ClipID before = clips.GetFocus();
		clips.Set(std::move(ids), focus);
		if (clips.GetFocus() != before)
			notes.Clear();
		points.Clear();
		if (const ClipPlace place = find::ClipByID(project, clips.GetFocus()))
			SelectTrack(place.track->id);
	}

	void Workspace::SelectDevice(TrackID track, DeviceID device) {
		if (track != tracks.GetFocus())
			tracks.Select(track);
		devices.Select(device);
	}

	void Workspace::SelectPoints(const ParamRef& param, std::vector<PointID> ids, PointID focus) {
		curve = param;
		points.Set(std::move(ids), focus);
		clips.Clear();
		notes.Clear();
	}

	Workspace::Slot Workspace::FindSlot(const Project& project, const Device& device) const {
		const Track* track = find::TrackByID(project, GetTrack(project));
		if (!track)
			return {};
		if (const Plugin* plugin = device.GetPlugin(); plugin && plugin->ref.instrument) {
			const auto isSound = [](const Ref<Clip>& clip) { return clip->GetAudio() != nullptr; };
			if (!edits::AcceptsClips(*track) || find::HasInstrument(track->devices) || std::ranges::any_of(track->clips, isSound))
				return {};
			const auto makesNotes = [](const Ref<Device>& other) { return other->GetPlugin() && other->GetPlugin()->makesNotes; };
			return {track->id, (usize)(std::ranges::find_if_not(track->devices, makesNotes) - track->devices.begin())};
		}
		if (const DevicePlace place = find::DeviceByID(project, devices.GetFocus()); place && place.track == track) {
			const OwnerID owner = place.chain ? OwnerID(place.chain->id) : OwnerID(track->id);
			if (edits::CanHold(project, owner, device))
				return {owner, place.index + 1};
		}
		return {track->id};
	}

	void Workspace::Update(const Document& document) {
		const Project& project = document.Get();
		if (document.GetSerial() != mSerial || !mProject) {
			mSerial = document.GetSerial();
			tracks.Select(project.tracks.empty() ? project.master->id : project.tracks.front()->id);
			clips.Clear();
			devices.Clear();
			notes.Clear();
			points.Clear();
			area = Area::Arrangement;
			reveal = {};
		} else if (document.GetRef() == mProject) {
			return;
		}

		std::unordered_set<TrackID> allTracks;
		std::unordered_set<ClipID> allClips;
		std::unordered_set<DeviceID> allDevices;
		const auto add = [&](const Track& track) {
			allTracks.insert(track.id);
			for (const Ref<Clip>& clip : track.clips)
				allClips.insert(clip->id);
			find::ForEachDevice(track.devices, [&](const Device& device) { allDevices.insert(device.id); });
		};
		add(*project.master);
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) { add(track); });

		const TrackID lost = tracks.GetFocus();
		tracks.Prune([&](TrackID id) { return allTracks.contains(id); });
		if (tracks.IsEmpty()) {
			const auto at = std::ranges::find(mLanes, lost);
			const auto exists = [&](TrackID id) { return allTracks.contains(id); };
			const auto below = std::find_if(at, mLanes.end(), exists);
			const auto above = std::find_if(std::make_reverse_iterator(at), mLanes.rend(), exists);
			tracks.Select(below != mLanes.end() ? *below : above != mLanes.rend() ? *above : project.master->id);
		}
		if (tracks.GetFocus() != lost)
			devices.Clear();
		clips.Prune([&](ClipID id) { return allClips.contains(id); });
		devices.Prune([&](DeviceID id) { return allDevices.contains(id); });

		if (!notes.IsEmpty()) {
			const ClipPlace place = find::ClipByID(project, clips.GetFocus());
			const Sequence* sequence = place && place.clip->GetMIDI() ? find::SequenceByID(project, place.clip->GetMIDI()->sequence) : nullptr;
			std::unordered_set<NoteID> allNotes;
			if (sequence) {
				for (const Note& note : sequence->notes)
					allNotes.insert(note.id);
			}
			notes.Prune([&](NoteID id) { return allNotes.contains(id); });
		}
		if (!points.IsEmpty()) {
			const Curve* shown = edits::FindCurve(project, curve);
			points.Prune([&](PointID id) { return shown && std::ranges::find(shown->points, id, &CurvePoint::id) != shown->points.end(); });
		}

		mProject = document.GetRef();
		mLanes = edits::GetLanes(project);
	}
}
