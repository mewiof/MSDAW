#include "Model/Project.h"

#include <algorithm>

namespace daw {
	Ref<Project> MakeProject() {
		auto master = std::make_shared<Track>();
		master->id = TrackID::New();
		master->kind = TrackKind::Master;
		master->name = "Master";
		auto project = std::make_shared<Project>();
		project->master = master;
		return project;
	}

	TempoMap MakeTempoMap(const Project& project) {
		const Curve* curve = find::CurveByKey(project.master->curves, (ParamKey)MixerParam::BPM);
		return TempoMap(project.bpm, curve ? curve->points : std::vector<CurvePoint>());
	}

	namespace find {
		static const Track* FindTrack(const std::vector<Ref<Track>>& tracks, TrackID id) {
			for (const Ref<Track>& track : tracks) {
				if (track->id == id)
					return track.get();
				if (const Track* found = FindTrack(track->children, id))
					return found;
			}
			return nullptr;
		}

		const Track* TrackByID(const Project& project, TrackID id) {
			if (project.master->id == id)
				return project.master.get();
			return FindTrack(project.tracks, id);
		}

		static const Track* FindParent(const std::vector<Ref<Track>>& tracks, TrackID id) {
			for (const Ref<Track>& track : tracks) {
				for (const Ref<Track>& child : track->children) {
					if (child->id == id)
						return track.get();
				}
				if (const Track* found = FindParent(track->children, id))
					return found;
			}
			return nullptr;
		}

		const Track* ParentOf(const Project& project, TrackID id) {
			return FindParent(project.tracks, id);
		}

		static ClipPlace FindClip(const std::vector<Ref<Track>>& tracks, ClipID id) {
			for (const Ref<Track>& track : tracks) {
				for (const Ref<Clip>& clip : track->clips) {
					if (clip->id == id)
						return {clip.get(), track.get()};
				}
				if (const ClipPlace found = FindClip(track->children, id))
					return found;
			}
			return {};
		}

		ClipPlace ClipByID(const Project& project, ClipID id) {
			return FindClip(project.tracks, id);
		}

		using ListVisitor = std::function<bool(const std::vector<Ref<Device>>& devices, const Chain* chain, const std::vector<const Device*>& racks)>;

		static bool VisitLists(const std::vector<Ref<Device>>& devices, const Chain* chain, std::vector<const Device*>& racks, const ListVisitor& visit) {
			if (visit(devices, chain, racks))
				return true;
			for (const Ref<Device>& device : devices) {
				const Rack* rack = device->GetRack();
				if (!rack)
					continue;
				racks.push_back(device.get());
				for (const Ref<Chain>& inner : rack->chains) {
					if (VisitLists(inner->devices, inner.get(), racks, visit))
						return true;
				}
				racks.pop_back();
			}
			return false;
		}

		static bool VisitTracks(const std::vector<Ref<Track>>& tracks, const std::function<bool(const Track&)>& visit) {
			for (const Ref<Track>& track : tracks) {
				if (visit(*track) || VisitTracks(track->children, visit))
					return true;
			}
			return false;
		}

		static bool VisitAllTracks(const Project& project, const std::function<bool(const Track&)>& visit) {
			return VisitTracks(project.tracks, visit) || visit(*project.master);
		}

		DevicePlace DeviceByID(const Project& project, DeviceID id) {
			DevicePlace place;
			const Track* track = TrackOfOwner(project, id);
			if (!track)
				return place;
			std::vector<const Device*> racks;
			VisitLists(track->devices, nullptr, racks, [&](const std::vector<Ref<Device>>& devices, const Chain* chain, const std::vector<const Device*>& around) {
				for (usize i = 0; i < devices.size(); ++i) {
					if (devices[i]->id == id) {
						place = {devices[i].get(), track, chain, around, i};
						return true;
					}
				}
				return false;
			});
			return place;
		}

		ChainPlace ChainByID(const Project& project, ChainID id) {
			ChainPlace place;
			const Track* track = TrackOfOwner(project, id);
			if (!track)
				return place;
			std::vector<const Device*> racks;
			VisitLists(track->devices, nullptr, racks, [&](const std::vector<Ref<Device>>&, const Chain* chain, const std::vector<const Device*>& around) {
				if (!chain || chain->id != id)
					return false;
				place = {chain, around.back(), track};
				return true;
			});
			return place;
		}

		const Sequence* SequenceByID(const Project& project, SequenceID id) {
			const auto found = std::lower_bound(project.sequences.begin(), project.sequences.end(), id, [](const Ref<Sequence>& sequence, SequenceID wanted) { return sequence->id < wanted; });
			return found != project.sequences.end() && (*found)->id == id ? found->get() : nullptr;
		}

		const Curve* CurveByKey(const std::vector<Ref<Curve>>& curves, ParamKey key) {
			for (const Ref<Curve>& curve : curves) {
				if (curve->key == key)
					return curve.get();
			}
			return nullptr;
		}

		template <typename Visit>
		static bool VisitOwners(const Track* track, const Rack& rack, Visit& visit);

		template <typename Visit>
		static bool VisitOwners(const OwnerPlace& around, const std::vector<Ref<Device>>& devices, Visit& visit) {
			return std::any_of(devices.begin(), devices.end(), [&](const Ref<Device>& device) {
				return visit(OwnerPlace{around.track, around.chain, device.get()}) || (device->GetRack() && VisitOwners(around.track, *device->GetRack(), visit));
			});
		}

		template <typename Visit>
		static bool VisitOwners(const Track* track, const Rack& rack, Visit& visit) {
			return std::any_of(rack.chains.begin(), rack.chains.end(), [&](const Ref<Chain>& chain) {
				const OwnerPlace place = {track, chain.get()};
				return visit(place) || VisitOwners(place, chain->devices, visit);
			});
		}

		bool HasOwner(const Track& track, OwnerID owner) {
			const auto isIt = [&](const OwnerPlace& place) { return place.GetID() == owner; };
			return isIt({&track}) || VisitOwners({&track}, track.devices, isIt);
		}

		bool HasOwner(const Rack& rack, OwnerID owner) {
			const auto isIt = [&](const OwnerPlace& place) { return place.GetID() == owner; };
			return VisitOwners(nullptr, rack, isIt);
		}

		OwnerPlace OwnerByID(const Project& project, OwnerID owner) {
			if (const Track* track = TrackByID(project, {owner.value}))
				return {track};
			OwnerPlace found;
			const auto isIt = [&](const OwnerPlace& place) {
				found = place.GetID() == owner ? place : OwnerPlace();
				return (bool)found;
			};
			VisitAllTracks(project, [&](const Track& track) { return VisitOwners({&track}, track.devices, isIt); });
			return found;
		}

		const Track* TrackOfOwner(const Project& project, OwnerID owner) {
			return OwnerByID(project, owner).track;
		}

		const std::vector<Ref<Curve>>* CurvesOfOwner(const Project& project, OwnerID owner) {
			const OwnerPlace place = OwnerByID(project, owner);
			if (!place)
				return nullptr;
			return place.device ? &place.device->curves : place.chain ? &place.chain->curves : &place.track->curves;
		}

		static void WalkTracks(const std::vector<Ref<Track>>& tracks, u32 depth, const std::function<void(const Track&, u32)>& visit) {
			for (const Ref<Track>& track : tracks) {
				visit(*track, depth);
				WalkTracks(track->children, depth + 1, visit);
			}
		}

		void ForEachTrack(const std::vector<Ref<Track>>& tracks, const std::function<void(const Track&, u32 depth)>& visit) {
			WalkTracks(tracks, 0, visit);
		}

		void ForEachDevice(const std::vector<Ref<Device>>& devices, const std::function<void(const Device&)>& visit) {
			for (const Ref<Device>& device : devices) {
				visit(*device);
				if (const Rack* rack = device->GetRack()) {
					for (const Ref<Chain>& chain : rack->chains)
						ForEachDevice(chain->devices, visit);
				}
			}
		}

		bool HasInstrument(const std::vector<Ref<Device>>& devices) {
			bool found = false;
			ForEachDevice(devices, [&](const Device& device) { found |= device.GetPlugin() && device.GetPlugin()->ref.instrument; });
			return found;
		}

		u32 CountSequenceUsers(const Project& project, SequenceID id) {
			u32 count = 0;
			ForEachTrack(project.tracks, [&](const Track& track, u32) {
				for (const Ref<Clip>& clip : track.clips) {
					const MIDIClip* midi = clip->GetMIDI();
					count += midi && midi->sequence == id;
				}
			});
			return count;
		}

		bool IsInside(const Track& root, TrackID id) {
			return root.id == id || FindTrack(root.children, id) != nullptr;
		}
	}

	OwnerIndex::OwnerIndex(Ref<Project> project) : mProject(std::move(project)) {
		const auto add = [this](const OwnerPlace& place) {
			mPlaces.push_back({place.GetID(), place});
			return false;
		};
		find::VisitAllTracks(*mProject, [&](const Track& track) { return add({&track}) || find::VisitOwners({&track}, track.devices, add); });
		std::ranges::sort(mPlaces, {}, &std::pair<OwnerID, OwnerPlace>::first);
	}

	OwnerPlace OwnerIndex::Find(OwnerID owner) const {
		const auto found = std::ranges::lower_bound(mPlaces, owner, {}, &std::pair<OwnerID, OwnerPlace>::first);
		return found != mPlaces.end() && found->first == owner ? found->second : OwnerPlace();
	}
}
