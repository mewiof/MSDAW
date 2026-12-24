#pragma once

#include "Model/Project.h"

namespace daw {
	// returned pointers valid until the node is removed
	class Draft {
	public:
		explicit Draft(Ref<Project> base) : mProject(std::move(base)) {}

		const Project& Get() const { return *mProject; }
		Ref<Project> Finish() { return std::move(mProject); }

		Project& EditProject();
		Track* EditTrack(TrackID id);
		Clip* EditClip(ClipID id);
		Sequence* EditSequence(SequenceID id);
		Device* EditDevice(DeviceID id);
		Chain* EditChain(ChainID id);

		struct TrackSlot {
			std::vector<Ref<Track>>* siblings = nullptr;
			usize index = 0;

			explicit operator bool() const { return siblings != nullptr; }
		};
		TrackSlot EditTrackSlot(TrackID id);

		struct DeviceSlot {
			std::vector<Ref<Device>>* siblings = nullptr;
			usize index = 0;

			explicit operator bool() const { return siblings != nullptr; }
		};
		DeviceSlot EditDeviceSlot(DeviceID id);

		std::vector<Ref<Device>>* EditDevices(OwnerID host);
		std::vector<Ref<Curve>>* EditCurves(OwnerID owner);

		template <typename T>
		static T& Own(Ref<T>& ref) {
			if (ref.use_count() != 1)
				ref = std::make_shared<T>(*ref);
			return const_cast<T&>(*ref);
		}
	private:
		Ref<Project> mProject;
	};
}
