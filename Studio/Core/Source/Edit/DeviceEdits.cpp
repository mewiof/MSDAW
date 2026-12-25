#include "Edit/DeviceEdits.h"

#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Edit/Clone.h"
#include "Edit/ParamRules.h"

#include <algorithm>
#include <functional>

namespace daw::edits {
	static bool Contains(const DeviceIDs& ids, DeviceID id) {
		return std::find(ids.begin(), ids.end(), id) != ids.end();
	}

	static u32 GetHeight(const Device& device) {
		const Rack* rack = device.GetRack();
		if (!rack)
			return 0;
		u32 inner = 0;
		for (const Ref<Chain>& chain : rack->chains) {
			for (const Ref<Device>& child : chain->devices)
				inner = std::max(inner, GetHeight(*child));
		}
		return inner + 1;
	}

	u32 GetDepth(const Project& project, OwnerID host) {
		const ChainPlace place = find::ChainByID(project, {host.value});
		if (!place)
			return 0;
		return (u32)find::DeviceByID(project, place.rack->id).racks.size() + 1;
	}

	bool CanHold(const Project& project, OwnerID host, const Device& device) {
		if (device.GetRack() && find::HasOwner(*device.GetRack(), host))
			return false;
		return GetDepth(project, host) + GetHeight(device) <= kMaxRackDepth;
	}

	bool InsertDevice(Draft& draft, OwnerID host, usize index, const Ref<Device>& device) {
		if (!CanHold(draft.Get(), host, *device))
			return false;
		std::vector<Ref<Device>>* devices = draft.EditDevices(host);
		if (!devices)
			return false;
		devices->insert(devices->begin() + (i64)std::min(index, devices->size()), device);
		return true;
	}

	DeviceIDs InsertDevices(Draft& draft, OwnerID host, usize index, const std::vector<Ref<Device>>& devices) {
		DeviceIDs inserted;
		for (const Ref<Device>& device : devices) {
			if (!InsertDevice(draft, host, index, device))
				continue;
			index = find::DeviceByID(draft.Get(), device->id).index + 1;
			inserted.push_back(device->id);
		}
		// once all are in, they can point to each other
		PruneReferences(draft);
		return inserted;
	}

	static std::vector<Ref<Device>> FindOutermost(const Project& project, const DeviceIDs& ids) {
		std::vector<Ref<Device>> found;
		const std::function<void(const std::vector<Ref<Device>>&)> collect = [&](const std::vector<Ref<Device>>& devices) {
			for (const Ref<Device>& device : devices) {
				if (Contains(ids, device->id)) {
					found.push_back(device);
				} else if (const Rack* rack = device->GetRack()) {
					for (const Ref<Chain>& chain : rack->chains)
						collect(chain->devices);
				}
			}
		};
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) { collect(track.devices); });
		collect(project.master->devices);
		return found;
	}

	static Ref<Device> TakeDevice(Draft& draft, DeviceID id) {
		const Draft::DeviceSlot slot = draft.EditDeviceSlot(id);
		if (!slot)
			return nullptr;
		Ref<Device> device = (*slot.siblings)[slot.index];
		slot.siblings->erase(slot.siblings->begin() + (i64)slot.index);
		return device;
	}

	void RemoveDevices(Draft& draft, const DeviceIDs& ids) {
		bool removed = false;
		for (const DeviceID id : ids)
			removed = TakeDevice(draft, id) != nullptr || removed;
		if (removed)
			PruneReferences(draft);
	}

	bool MoveDevices(Draft& draft, const DeviceIDs& ids, OwnerID host, usize index) {
		const Track* track = find::TrackByID(draft.Get(), {host.value});
		const ChainPlace chain = find::ChainByID(draft.Get(), {host.value});
		if (!track && !chain)
			return false;
		const std::vector<Ref<Device>>& devices = track ? track->devices : chain.chain->devices;
		index = std::min(index, devices.size());
		const usize before = (usize)std::count_if(devices.begin(), devices.begin() + (i64)index, [&](const Ref<Device>& device) { return Contains(ids, device->id); });
		const std::vector<Ref<Device>> moving = FindOutermost(draft.Get(), ids);
		if (moving.empty() || !std::all_of(moving.begin(), moving.end(), [&](const Ref<Device>& device) { return CanHold(draft.Get(), host, *device); }))
			return false;
		for (const Ref<Device>& device : moving)
			TakeDevice(draft, device->id);
		std::vector<Ref<Device>>& target = *draft.EditDevices(host);
		target.insert(target.begin() + (i64)(index - before), moving.begin(), moving.end());
		PruneReferences(draft);
		return true;
	}

	std::vector<Ref<Device>> CopyDevices(const Project& project, const DeviceIDs& ids) {
		return CloneDevices(FindOutermost(project, ids));
	}

	DeviceIDs DuplicateDevices(Draft& draft, const DeviceIDs& ids) {
		const std::vector<Ref<Device>> originals = FindOutermost(draft.Get(), ids);
		const std::vector<Ref<Device>> copies = CloneDevices(originals, &draft);
		DeviceIDs result;
		for (usize i = 0; i < copies.size(); ++i) {
			const Draft::DeviceSlot slot = draft.EditDeviceSlot(originals[i]->id);
			slot.siblings->insert(slot.siblings->begin() + (i64)slot.index + 1, copies[i]);
			result.push_back(copies[i]->id);
		}
		return result;
	}

	void SetDevicesEnabled(Draft& draft, const DeviceIDs& ids, bool enabled) {
		for (const DeviceID id : ids) {
			if (Device* device = draft.EditDevice(id))
				device->enabled = enabled;
		}
	}

	void SetDeviceName(Draft& draft, DeviceID id, std::string name) {
		if (Device* device = draft.EditDevice(id))
			device->name = std::move(name);
	}

	DeviceID GroupDevices(Draft& draft, const DeviceIDs& ids) {
		if (ids.empty())
			return {};
		const DevicePlace first = find::DeviceByID(draft.Get(), ids.front());
		if (!first)
			return {};
		const OwnerID host = first.chain ? OwnerID(first.chain->id) : OwnerID(first.track->id);
		const std::vector<Ref<Device>>& siblings = first.chain ? first.chain->devices : first.track->devices;
		DeviceIDs grouped;
		usize index = siblings.size();
		bool instrument = false;
		u32 height = 0;
		for (usize i = 0; i < siblings.size(); ++i) {
			if (!Contains(ids, siblings[i]->id))
				continue;
			grouped.push_back(siblings[i]->id);
			index = std::min(index, i);
			height = std::max(height, GetHeight(*siblings[i]));
			instrument |= find::HasInstrument({siblings[i]});
		}
		if (GetDepth(draft.Get(), host) + height + 1 > kMaxRackDepth)
			return {};

		auto chain = std::make_shared<Chain>(*MakeChain("Chain"));
		for (const DeviceID id : grouped)
			chain->devices.push_back(TakeDevice(draft, id));
		auto rack = std::make_shared<Device>(*MakeDevice("Rack"));
		if (instrument)
			rack->name = "Instrument Rack";
		rack->GetRack()->chains = {chain};
		std::vector<Ref<Device>>& target = *draft.EditDevices(host);
		target.insert(target.begin() + (i64)index, rack);
		PruneReferences(draft);
		return rack->id;
	}

	bool CanUngroup(const Device& rack) {
		return rack.GetRack() && rack.GetRack()->chains.size() <= 1;
	}

	DeviceIDs UngroupRack(Draft& draft, DeviceID id) {
		const DevicePlace place = find::DeviceByID(draft.Get(), id);
		if (!place || !CanUngroup(*place.device))
			return {};
		const Draft::DeviceSlot slot = draft.EditDeviceSlot(id);
		const Ref<Device> rack = (*slot.siblings)[slot.index];
		slot.siblings->erase(slot.siblings->begin() + (i64)slot.index);
		DeviceIDs released;
		if (!rack->GetRack()->chains.empty()) {
			const std::vector<Ref<Device>>& devices = rack->GetRack()->chains.front()->devices;
			slot.siblings->insert(slot.siblings->begin() + (i64)slot.index, devices.begin(), devices.end());
			for (const Ref<Device>& device : devices)
				released.push_back(device->id);
		}
		PruneReferences(draft);
		return released;
	}

	void PruneReferences(Draft& draft) {
		// collect 1st, an edit can free nodes mid-walk
		DeviceIDs broken;
		const Project& project = draft.Get();
		const auto pointsNowhere = [&](const ParamRef& param) { return !find::TrackOfOwner(project, param.owner); };
		const auto check = [&](const Device& device) {
			if (const Rack* rack = device.GetRack()) {
				if (std::any_of(rack->mappings.begin(), rack->mappings.end(), [&](const Mapping& mapping) { return !find::HasOwner(*rack, mapping.target.owner); }))
					broken.push_back(device.id);
			}
			if (const Modulator* modulator = device.GetModulator()) {
				if (std::any_of(modulator->targets.begin(), modulator->targets.end(), [&](const ModulatorTarget& target) { return pointsNowhere(target.param); }))
					broken.push_back(device.id);
			}
		};
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) { find::ForEachDevice(track.devices, check); });
		find::ForEachDevice(project.master->devices, check);
		for (const DeviceID id : broken) {
			Device& device = *draft.EditDevice(id);
			if (Rack* rack = device.GetRack())
				std::erase_if(rack->mappings, [&](const Mapping& mapping) { return !find::HasOwner(*rack, mapping.target.owner); });
			if (Modulator* modulator = device.GetModulator())
				std::erase_if(modulator->targets, [&](const ModulatorTarget& target) { return !find::TrackOfOwner(draft.Get(), target.param.owner); });
		}
	}

	const ParamSpec* FindSpec(const Project& project, const ParamRef& param) {
		return FindSpec(find::OwnerByID(project, param.owner), param.key);
	}

	bool CanAutomate(const Project& project, const ParamRef& param) {
		return CanAutomate(find::OwnerByID(project, param.owner), param.key);
	}

	std::optional<f64> GetParam(const Project& project, const ParamRef& param) {
		return GetParam(project, find::OwnerByID(project, param.owner), param.key);
	}

	static void SetMixerParam(Mixer& mixer, ParamKey key, f64 value) {
		if (key == (ParamKey)MixerParam::Volume)
			mixer.volumeDb = params::Clamp(GetMixerSpec(MixerParam::Volume), value);
		else if (key == (ParamKey)MixerParam::Pan)
			mixer.pan = params::Clamp(GetMixerSpec(MixerParam::Pan), value);
	}

	void SetParam(Draft& draft, const ParamRef& param, f64 value) {
		const OwnerPlace owner = find::OwnerByID(draft.Get(), param.owner);
		if (!owner)
			return;
		if (owner.IsMaster() && param.key == (ParamKey)MixerParam::BPM) {
			draft.EditProject().bpm = params::Clamp(GetMixerSpec(MixerParam::BPM), value);
			return;
		}
		if (!owner.device) {
			SetMixerParam(owner.chain ? draft.EditChain(owner.chain->id)->mixer : draft.EditTrack(owner.track->id)->mixer, param.key, value);
			return;
		}
		const ParamSpec* spec = FindSpec(owner, param.key);
		Device* device = draft.EditDevice(owner.device->id);
		if (Plugin* plugin = device->GetPlugin()) {
			const auto at = std::lower_bound(plugin->values.begin(), plugin->values.end(), param.key, [](const PluginParamValue& entry, ParamKey key) { return entry.key < key; });
			value = std::clamp(value, 0.0, 1.0);
			if (at != plugin->values.end() && at->key == param.key)
				at->value = value;
			else
				plugin->values.insert(at, {param.key, value});
			return;
		}
		if (spec)
			device->values[param.key] = params::Clamp(*spec, value);
	}

	void AddPanelControl(Draft& draft, DeviceID id, ParamKey key) {
		Device* device = draft.EditDevice(id);
		Plugin* plugin = device ? device->GetPlugin() : nullptr;
		if (plugin && std::find(plugin->panel.begin(), plugin->panel.end(), key) == plugin->panel.end())
			plugin->panel.push_back(key);
	}

	void RemovePanelControl(Draft& draft, DeviceID id, ParamKey key) {
		Device* device = draft.EditDevice(id);
		if (Plugin* plugin = device ? device->GetPlugin() : nullptr)
			std::erase(plugin->panel, key);
	}

	void SetPanel(Draft& draft, DeviceID id, std::vector<ParamKey> keys) {
		Device* device = draft.EditDevice(id);
		if (Plugin* plugin = device ? device->GetPlugin() : nullptr)
			plugin->panel = std::move(keys);
	}

	static Rack* EditRack(Draft& draft, DeviceID id) {
		Device* device = draft.EditDevice(id);
		return device ? device->GetRack() : nullptr;
	}

	ChainID AddChain(Draft& draft, DeviceID rackID, std::string name) {
		Rack* rack = EditRack(draft, rackID);
		if (!rack)
			return {};
		rack->chains.push_back(MakeChain(std::move(name)));
		return rack->chains.back()->id;
	}

	void RemoveChain(Draft& draft, ChainID id) {
		const ChainPlace place = find::ChainByID(draft.Get(), id);
		if (!place)
			return;
		std::erase_if(EditRack(draft, place.rack->id)->chains, [&](const Ref<Chain>& chain) { return chain->id == id; });
		PruneReferences(draft);
	}

	void MoveChain(Draft& draft, ChainID id, usize index) {
		const ChainPlace place = find::ChainByID(draft.Get(), id);
		if (!place)
			return;
		std::vector<Ref<Chain>>& chains = EditRack(draft, place.rack->id)->chains;
		const auto found = std::find_if(chains.begin(), chains.end(), [&](const Ref<Chain>& chain) { return chain->id == id; });
		const usize from = (usize)(found - chains.begin());
		const Ref<Chain> chain = *found;
		chains.erase(found);
		index = std::min(index > from ? index - 1 : index, chains.size());
		chains.insert(chains.begin() + (i64)index, chain);
	}

	bool CanMap(const Project& project, DeviceID rack, const ParamRef& target) {
		const OwnerPlace place = find::OwnerByID(project, rack);
		return place.device && CanMap(*place.device, find::OwnerByID(project, target.owner), target.key);
	}

	void MapMacro(Draft& draft, DeviceID rackID, u32 macro, const ParamRef& target, f64 minimum, f64 maximum, f64 position) {
		if (macro >= kMacroCount || !CanMap(draft.Get(), rackID, target))
			return;
		Device& device = *draft.EditDevice(rackID);
		std::vector<Mapping>& mappings = device.GetRack()->mappings;
		std::erase_if(mappings, [&](const Mapping& mapping) { return mapping.target == target; });
		if (std::none_of(mappings.begin(), mappings.end(), [&](const Mapping& mapping) { return mapping.macro == macro; }))
			device.values[macro] = std::clamp(position, 0.0, 1.0) * kMacroMaximum;
		mappings.push_back({macro, target, minimum, maximum});
	}

	void UnmapMacro(Draft& draft, DeviceID rackID, u32 macro) {
		if (Rack* rack = EditRack(draft, rackID))
			std::erase_if(rack->mappings, [&](const Mapping& mapping) { return mapping.macro == macro; });
	}

	void Unmap(Draft& draft, DeviceID rackID, const ParamRef& target) {
		if (Rack* rack = EditRack(draft, rackID))
			std::erase_if(rack->mappings, [&](const Mapping& mapping) { return mapping.target == target; });
	}

	void SetMappingRange(Draft& draft, DeviceID rackID, const ParamRef& target, f64 minimum, f64 maximum) {
		Rack* rack = EditRack(draft, rackID);
		if (!rack)
			return;
		for (Mapping& mapping : rack->mappings) {
			if (mapping.target == target) {
				mapping.minimum = minimum;
				mapping.maximum = maximum;
			}
		}
	}

	bool CanModulate(const Project& project, DeviceID modulator, const ParamRef& target) {
		const OwnerPlace place = find::OwnerByID(project, modulator);
		return place.device && CanModulate(*place.device, find::OwnerByID(project, target.owner), target.key);
	}

	void AddTarget(Draft& draft, DeviceID id, const ParamRef& target, f64 minimum, f64 maximum) {
		if (!CanModulate(draft.Get(), id, target))
			return;
		Device* device = draft.EditDevice(id);
		if (!device || !device->GetModulator())
			return;
		std::vector<ModulatorTarget>& targets = device->GetModulator()->targets;
		if (std::none_of(targets.begin(), targets.end(), [&](const ModulatorTarget& entry) { return entry.param == target; }))
			targets.push_back({target, minimum, maximum, true});
	}

	void RemoveTarget(Draft& draft, DeviceID id, const ParamRef& target) {
		Device* device = draft.EditDevice(id);
		if (device && device->GetModulator())
			std::erase_if(device->GetModulator()->targets, [&](const ModulatorTarget& entry) { return entry.param == target; });
	}

	void SetSidechainSource(Draft& draft, DeviceID id, TrackID source) {
		const Track* track = find::TrackByID(draft.Get(), source);
		const std::string name = track ? track->name : std::string();
		Device* device = draft.EditDevice(id);
		if (!device || !device->GetSidechain())
			return;
		device->GetSidechain()->source = source;
		device->GetSidechain()->sourceName = name;
	}

	void GuessSidechainSource(Draft& draft, DeviceID id) {
		const DevicePlace place = find::DeviceByID(draft.Get(), id);
		if (!place || !place.device->GetSidechain() || place.device->GetSidechain()->source)
			return;
		TrackID source;
		find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) {
			if (!source && track.id != place.track->id && ContainsNoCase(track.name, "kick"))
				source = track.id;
		});
		if (source)
			SetSidechainSource(draft, id, source);
	}
}
