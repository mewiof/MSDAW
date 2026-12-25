#include "Format/LegacyNames.h"

#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"
#include "Format/FormatShared.h"

#include <algorithm>
#include <optional>

namespace daw {
	static std::optional<ParamKey> FindByName(const std::vector<PluginParamName>& params, const std::string& name) {
		const auto found = std::find_if(params.begin(), params.end(), [&](const PluginParamName& param) { return param.name == name; });
		return found != params.end() ? std::optional(found->key) : std::nullopt;
	}

	bool BindPluginParams(Draft& draft, DeviceID id, const std::vector<PluginParamName>& params) {
		const auto waits = [&](const ParamRef& param) { return param.owner.value == id.value && param.key == kUnresolvedParam; };
		std::vector<DeviceID> holders;
		const auto collect = [&](const Device& device) {
			const Rack* rack = device.GetRack();
			const Modulator* modulator = device.GetModulator();
			if ((rack && std::any_of(rack->mappings.begin(), rack->mappings.end(), [&](const Mapping& mapping) { return waits(mapping.target); })) || (modulator && std::any_of(modulator->targets.begin(), modulator->targets.end(), [&](const ModulatorTarget& target) { return waits(target.param); })))
				holders.push_back(device.id);
		};
		find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) { find::ForEachDevice(track.devices, collect); });
		find::ForEachDevice(draft.Get().master->devices, collect);

		const auto bind = [&](ParamRef& param) {
			if (!waits(param))
				return false;
			const std::optional<ParamKey> key = FindByName(params, param.name);
			param.key = key.value_or(kUnresolvedParam);
			return !key;
		};
		for (const DeviceID holder : holders) {
			Device& device = *draft.EditDevice(holder);
			if (Rack* rack = device.GetRack())
				std::erase_if(rack->mappings, [&](Mapping& mapping) { return bind(mapping.target); });
			if (Modulator* modulator = device.GetModulator())
				std::erase_if(modulator->targets, [&](ModulatorTarget& target) { return bind(target.param); });
		}

		const DevicePlace place = find::DeviceByID(draft.Get(), id);
		const Plugin* current = place ? place.device->GetPlugin() : nullptr;
		if (!current || (current->legacyPanel.empty() && current->legacyValues.empty()))
			return !holders.empty();
		Plugin& plugin = *draft.EditDevice(id)->GetPlugin();
		for (const u32 index : plugin.legacyPanel) {
			if (index < params.size())
				plugin.panel.push_back(params[index].key);
		}
		for (const auto& [index, value] : plugin.legacyValues) {
			if (index < params.size())
				plugin.values.push_back({params[index].key, value});
		}
		std::sort(plugin.values.begin(), plugin.values.end(), [](const PluginParamValue& a, const PluginParamValue& b) { return a.key < b.key; });
		plugin.legacyPanel.clear();
		plugin.legacyValues.clear();
		return true;
	}

	namespace {
		enum class Search : u8 {
			Nowhere,
			Found,
			Unknown
		};
	}

	static Search FindInDevices(const std::vector<Ref<Device>>& devices, const std::string& name, const PluginNameLookup& lookup, ParamRef& out) {
		for (const Ref<Device>& device : devices) {
			if (device->GetPlugin()) {
				const std::vector<PluginParamName>* params = lookup(device->id);
				if (!params)
					return Search::Unknown;
				if (const std::optional<ParamKey> key = FindByName(*params, name)) {
					out = {device->id, *key, name};
					return Search::Found;
				}
				continue;
			}
			if (const ParamSpec* spec = FindParam(*FindDeviceType(device->type), name)) {
				out = {device->id, spec->key, name};
				return Search::Found;
			}
			if (const Rack* rack = device->GetRack()) {
				for (const Ref<Chain>& chain : rack->chains) {
					const Search inside = FindInDevices(chain->devices, name, lookup, out);
					if (inside != Search::Nowhere)
						return inside;
				}
			}
		}
		return Search::Nowhere;
	}

	std::optional<ParamRef> FindParamByName(const Track& track, const std::string& name, const PluginNameLookup& lookup) {
		for (const MixerParam mixer : {MixerParam::Volume, MixerParam::Pan, MixerParam::BPM}) {
			if (name == GetMixerSpec(mixer).id && (mixer != MixerParam::BPM || track.IsMaster()))
				return ParamRef{track.id, (ParamKey)mixer, name};
		}
		ParamRef param;
		return FindInDevices(track.devices, name, lookup, param) == Search::Found ? std::optional(param) : std::nullopt;
	}

	void ResolveCurves(Draft& draft, TrackID id, const PluginNameLookup& lookup) {
		const Track* track = find::TrackByID(draft.Get(), id);
		if (!track || track->unresolved.empty())
			return;
		std::vector<Ref<Curve>> waiting;
		std::vector<std::pair<OwnerID, Ref<Curve>>> resolved;
		for (const Ref<Curve>& curve : track->unresolved) {
			const std::optional<ParamRef> param = FindParamByName(*track, curve->name, lookup);
			if (!param) {
				waiting.push_back(curve);
				continue;
			}
			auto bound = std::make_shared<Curve>(*curve);
			bound->key = param->key;
			format::LimitValues(*bound, edits::FindSpec(draft.Get(), *param));
			resolved.push_back({param->owner, bound});
		}
		if (resolved.empty())
			return;
		draft.EditTrack(id)->unresolved = std::move(waiting);
		for (const auto& [owner, curve] : resolved) {
			std::vector<Ref<Curve>>& curves = *draft.EditCurves(owner);
			if (!find::CurveByKey(curves, curve->key))
				curves.push_back(curve);
		}
	}
}
