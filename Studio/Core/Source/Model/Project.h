#pragma once

#include "Base/ID.h"
#include "Base/Types.h"
#include "Model/Clip.h"
#include "Model/Color.h"
#include "Model/Curve.h"
#include "Model/Device.h"
#include "Time/TempoMap.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace daw {
	enum class TrackKind : u8 {
		Track,
		Group,
		Master
	};

	struct Track {
		TrackID id;
		TrackKind kind = TrackKind::Track;
		std::string name;
		Color color;
		Mixer mixer;
		std::vector<Ref<Curve>> curves;
		std::vector<Ref<Device>> devices;
		std::vector<Ref<Clip>> clips;
		std::vector<Ref<Track>> children;

		std::vector<Ref<Curve>> unresolved;

		bool IsGroup() const { return kind == TrackKind::Group; }
		bool IsMaster() const { return kind == TrackKind::Master; }
	};

	struct Project {
		f64 bpm = 120.0;
		TimeSignature signature;
		Ref<Track> master;
		std::vector<Ref<Track>> tracks;
		std::vector<Ref<Sequence>> sequences;
	};

	Ref<Project> MakeProject();

	TempoMap MakeTempoMap(const Project& project);

	struct DevicePlace {
		const Device* device = nullptr;
		const Track* track = nullptr;
		const Chain* chain = nullptr;
		std::vector<const Device*> racks;
		usize index = 0;

		explicit operator bool() const { return device != nullptr; }
	};

	struct ClipPlace {
		const Clip* clip = nullptr;
		const Track* track = nullptr;

		explicit operator bool() const { return clip != nullptr; }
	};

	struct ChainPlace {
		const Chain* chain = nullptr;
		const Device* rack = nullptr;
		const Track* track = nullptr;

		explicit operator bool() const { return chain != nullptr; }
	};

	// chain = the owner or around the device
	struct OwnerPlace {
		const Track* track = nullptr;
		const Chain* chain = nullptr;
		const Device* device = nullptr;

		explicit operator bool() const { return track != nullptr; }
		bool IsMaster() const { return track && track->IsMaster() && !chain && !device; }
		OwnerID GetID() const { return device ? OwnerID(device->id) : chain ? OwnerID(chain->id) : track ? OwnerID(track->id) : OwnerID(); }
	};

	namespace find {
		const Track* TrackByID(const Project& project, TrackID id);
		const Track* ParentOf(const Project& project, TrackID id);
		ClipPlace ClipByID(const Project& project, ClipID id);
		DevicePlace DeviceByID(const Project& project, DeviceID id);
		ChainPlace ChainByID(const Project& project, ChainID id);
		const Sequence* SequenceByID(const Project& project, SequenceID id);
		const Curve* CurveByKey(const std::vector<Ref<Curve>>& curves, ParamKey key);

		OwnerPlace OwnerByID(const Project& project, OwnerID owner);
		const Track* TrackOfOwner(const Project& project, OwnerID owner);
		const std::vector<Ref<Curve>>* CurvesOfOwner(const Project& project, OwnerID owner);

		void ForEachTrack(const std::vector<Ref<Track>>& tracks, const std::function<void(const Track&, u32 depth)>& visit);
		void ForEachDevice(const std::vector<Ref<Device>>& devices, const std::function<void(const Device&)>& visit);

		bool HasInstrument(const std::vector<Ref<Device>>& devices);
		bool HasOwner(const Track& track, OwnerID owner);
		bool HasOwner(const Rack& rack, OwnerID owner);

		u32 CountSequenceUsers(const Project& project, SequenceID id);

		bool IsInside(const Track& root, TrackID id);
	}

	class OwnerIndex {
	public:
		OwnerIndex() = default;
		explicit OwnerIndex(Ref<Project> project);

		const Ref<Project>& GetProject() const { return mProject; }
		OwnerPlace Find(OwnerID owner) const;
	private:
		Ref<Project> mProject;
		std::vector<std::pair<OwnerID, OwnerPlace>> mPlaces;
	};
}
