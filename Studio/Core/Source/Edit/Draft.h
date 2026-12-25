#pragma once

#include "Model/Project.h"

#include <utility>
#include <vector>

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

		// ids of any node, a copy starts with the view of its original
		using Copies = std::vector<std::pair<u64, u64>>;
		void AddCopy(u64 original, u64 copy) { mCopies.emplace_back(original, copy); }
		const Copies& GetCopies() const { return mCopies; }
	private:
		Ref<Project> mProject;
		Copies mCopies;
	};
}
