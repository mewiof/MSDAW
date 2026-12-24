#include "Edit/Draft.h"

#include <algorithm>

namespace daw {
	Project& Draft::EditProject() {
		return Own(mProject);
	}

	static bool Contains(const std::vector<Ref<Track>>& tracks, TrackID id) {
		return std::any_of(tracks.begin(), tracks.end(), [&](const Ref<Track>& track) { return find::IsInside(*track, id); });
	}

	static Draft::TrackSlot DescendToTrack(std::vector<Ref<Track>>& tracks, TrackID id) {
		for (usize i = 0; i < tracks.size(); ++i) {
			if (tracks[i]->id == id)
				return {&tracks, i};
			if (Contains(tracks[i]->children, id))
				return DescendToTrack(Draft::Own(tracks[i]).children, id);
		}
		return {};
	}

	Draft::TrackSlot Draft::EditTrackSlot(TrackID id) {
		if (!Contains(mProject->tracks, id))
			return {};
		return DescendToTrack(EditProject().tracks, id);
	}

	Track* Draft::EditTrack(TrackID id) {
		if (mProject->master->id == id)
			return &Own(EditProject().master);
		const TrackSlot slot = EditTrackSlot(id);
		return slot ? &Own((*slot.siblings)[slot.index]) : nullptr;
	}

	Clip* Draft::EditClip(ClipID id) {
		const ClipPlace place = find::ClipByID(*mProject, id);
		if (!place)
			return nullptr;
		std::vector<Ref<Clip>>& clips = EditTrack(place.track->id)->clips;
		const auto found = std::find_if(clips.begin(), clips.end(), [&](const Ref<Clip>& clip) { return clip->id == id; });
		return &Own(*found);
	}

	Sequence* Draft::EditSequence(SequenceID id) {
		if (!find::SequenceByID(*mProject, id))
			return nullptr;
		std::vector<Ref<Sequence>>& sequences = EditProject().sequences;
		const auto found = std::find_if(sequences.begin(), sequences.end(), [&](const Ref<Sequence>& sequence) { return sequence->id == id; });
		return &Own(*found);
	}

	std::vector<Ref<Device>>* Draft::EditDevices(OwnerID host) {
		if (Track* track = EditTrack({host.value}))
			return &track->devices;
		Chain* chain = EditChain({host.value});
		return chain ? &chain->devices : nullptr;
	}

	Draft::DeviceSlot Draft::EditDeviceSlot(DeviceID id) {
		const DevicePlace place = find::DeviceByID(*mProject, id);
		if (!place)
			return {};
		const OwnerID host = place.chain ? OwnerID(place.chain->id) : OwnerID(place.track->id);
		const usize index = place.index;
		return {EditDevices(host), index};
	}

	Device* Draft::EditDevice(DeviceID id) {
		const DeviceSlot slot = EditDeviceSlot(id);
		return slot ? &Own((*slot.siblings)[slot.index]) : nullptr;
	}

	Chain* Draft::EditChain(ChainID id) {
		const ChainPlace place = find::ChainByID(*mProject, id);
		if (!place)
			return nullptr;
		Device* device = EditDevice(place.rack->id);
		std::vector<Ref<Chain>>& chains = device->GetRack()->chains;
		const auto found = std::find_if(chains.begin(), chains.end(), [&](const Ref<Chain>& chain) { return chain->id == id; });
		return &Own(*found);
	}

	std::vector<Ref<Curve>>* Draft::EditCurves(OwnerID owner) {
		if (Track* track = EditTrack({owner.value}))
			return &track->curves;
		if (Device* device = EditDevice({owner.value}))
			return &device->curves;
		Chain* chain = EditChain({owner.value});
		return chain ? &chain->curves : nullptr;
	}
}
