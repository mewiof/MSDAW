#pragma once

#include "Edit/ClipEdits.h"
#include "Screen/Selection.h"
#include "Session/Document.h"

#include <optional>
#include <vector>

namespace daw {
	enum class Area : u8 {
		Arrangement,
		Automation,
		Tracks,
		Devices,
		Notes,
		Library
	};

	class Workspace {
	public:
		Area area = Area::Arrangement;
		// keys should not change things nobody sees. Expanded = only the clip panel is visible
		void LeaveHiddenArea(bool library, bool panelOpen, bool expanded);

		Selection<TrackID> tracks;
		Selection<ClipID> clips;
		Selection<DeviceID> devices;
		Selection<NoteID> notes;
		ParamRef curve;
		Selection<PointID> points;

		TrackID GetTrack(const Project& project) const { return tracks.GetFocus() ? tracks.GetFocus() : project.master->id; }
		void SelectTrack(TrackID track);
		void SelectClips(const Project& project, std::vector<ClipID> ids, ClipID focus = {});
		void SelectDevice(TrackID track, DeviceID device);
		void SelectPoints(const ParamRef& param, std::vector<PointID> ids, PointID focus = {});

		struct Slot {
			OwnerID owner;
			usize index = (usize)-1;
		};
		Slot FindSlot(const Project& project, const Device& device) const;

		void Update(const Document& document);

		edits::ClipClipboard copiedClips;
		std::vector<Ref<Device>> copiedDevices;
		std::vector<Note> copiedNotes;
		std::vector<CurvePoint> copiedPoints;

		enum class Panel : u8 {
			Devices,
			Clip
		};
		Panel panel = Panel::Devices;

		std::optional<TrackID> reveal;
	private:
		Ref<Project> mProject;
		u32 mSerial = 0;
		std::vector<TrackID> mLanes;
		TrackID mTrack;
		ClipID mClip;
	};
}
