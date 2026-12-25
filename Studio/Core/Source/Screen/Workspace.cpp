#include "Screen/Workspace.h"

#include "Edit/CurveEdits.h"
#include "Edit/DeviceEdits.h"
#include "Screen/LaneLayout.h"

#include <algorithm>
#include <unordered_set>

namespace daw {
	namespace {
		template <typename ID, typename Walk>
		void KeepExisting(Selection<ID>& selection, Walk&& walk) {
			if (selection.IsEmpty())
				return;
			std::vector<ID> found;
			walk([&](ID id) {
				if (selection.Contains(id))
					found.push_back(id);
			});
			if (found.size() == selection.GetCount())
				return;
			const std::unordered_set<ID> exists(found.begin(), found.end());
			selection.Prune([&](ID id) { return exists.contains(id); });
		}
	}

	void Workspace::LeaveHiddenArea(bool library, bool panelOpen, bool expanded) {
		const bool devices = panelOpen && panel == Panel::Devices;
		const bool notes = panelOpen && panel == Panel::Clip;
		if (expanded)
			area = Area::Notes;
		else if ((area == Area::Library && !library) || (area == Area::Devices && !devices) || (area == Area::Notes && !notes))
			area = Area::Arrangement;
	}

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
		if (curve.owner && !screen::IsShown(project, document.view, curve)) {
			curve = {};
			points.Clear();
		}
		if (document.GetSerial() != mSerial || !mProject) {
			mSerial = document.GetSerial();
			tracks.Select(project.tracks.empty() ? project.master->id : project.tracks.front()->id);
			clips.Clear();
			devices.Clear();
			notes.Clear();
			points.Clear();
			area = Area::Arrangement;
			reveal = {};
		} else if (document.GetRef() == mProject && tracks.GetFocus() == mTrack && clips.GetFocus() == mClip) {
			return;
		}

		const TrackID lost = tracks.GetFocus();
		KeepExisting(tracks, [&](const auto& visit) {
			visit(project.master->id);
			find::ForEachTrack(project.tracks, [&](const Track& track, u32) { visit(track.id); });
		});
		if (tracks.IsEmpty()) {
			const auto at = std::ranges::find(mLanes, lost);
			const auto exists = [&](TrackID id) { return find::TrackByID(project, id) != nullptr; };
			const auto below = std::find_if(at, mLanes.end(), exists);
			const auto above = std::find_if(std::make_reverse_iterator(at), mLanes.rend(), exists);
			const LaneLayout lanes(project, document.view, {});
			const Lane* next = lanes.FindShown(project, below != mLanes.end() ? *below : above != mLanes.rend() ? *above : TrackID());
			tracks.Select(next ? next->track : project.master->id);
		}
		KeepExisting(clips, [&](const auto& visit) {
			find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
				for (const Ref<Clip>& clip : track.clips)
					visit(clip->id);
			});
		});
		KeepExisting(devices, [&](const auto& visit) { find::ForEachDevice(find::TrackByID(project, tracks.GetFocus())->devices, [&](const Device& device) { visit(device.id); }); });
		KeepExisting(notes, [&](const auto& visit) {
			const ClipPlace place = find::ClipByID(project, clips.GetFocus());
			const MIDIClip* midi = place ? place.clip->GetMIDI() : nullptr;
			if (const Sequence* sequence = midi ? find::SequenceByID(project, midi->sequence) : nullptr) {
				for (const Note& note : sequence->notes)
					visit(note.id);
			}
		});
		KeepExisting(points, [&](const auto& visit) {
			if (const Curve* shown = edits::FindCurve(project, curve)) {
				for (const CurvePoint& point : shown->points)
					visit(point.id);
			}
		});

		mProject = document.GetRef();
		mLanes = edits::GetLanes(project);
		mTrack = tracks.GetFocus();
		mClip = clips.GetFocus();
	}
}
