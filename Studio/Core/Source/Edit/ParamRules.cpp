#include "Edit/ParamRules.h"

#include "Devices/DeviceTypes.h"

#include <algorithm>

namespace daw::edits {
	const ParamSpec* FindSpec(const OwnerPlace& owner, ParamKey key) {
		if (!owner)
			return nullptr;
		if (!owner.device)
			return key <= (ParamKey)(owner.IsMaster() ? MixerParam::BPM : MixerParam::Pan) ? &GetMixerSpec((MixerParam)key) : nullptr;
		const DeviceType* type = owner.device->GetPlugin() ? nullptr : FindDeviceType(owner.device->type);
		return type && key < type->params.size() ? &type->params[key] : nullptr;
	}

	std::optional<f64> GetParam(const Project& project, const OwnerPlace& owner, ParamKey key) {
		if (!owner)
			return {};
		if (!owner.device) {
			const Mixer& mixer = owner.chain ? owner.chain->mixer : owner.track->mixer;
			if (key == (ParamKey)MixerParam::Volume)
				return mixer.volumeDb;
			if (key == (ParamKey)MixerParam::Pan)
				return mixer.pan;
			return owner.IsMaster() && key == (ParamKey)MixerParam::BPM ? std::optional(project.bpm) : std::nullopt;
		}
		if (const Plugin* plugin = owner.device->GetPlugin()) {
			const auto value = std::ranges::lower_bound(plugin->values, key, {}, &PluginParamValue::key);
			return value != plugin->values.end() && value->key == key ? std::optional(value->value) : std::nullopt;
		}
		return key < owner.device->values.size() ? std::optional(owner.device->values[key]) : std::nullopt;
	}

	bool CanAutomate(const OwnerPlace& owner, ParamKey key) {
		const ParamSpec* spec = FindSpec(owner, key);
		return !spec || spec->automatable;
	}

	bool CanMap(const Device& rack, const OwnerPlace& target, ParamKey key) {
		return rack.GetRack() && find::HasOwner(*rack.GetRack(), target.GetID()) && CanAutomate(target, key);
	}

	bool CanModulate(const Device& modulator, const OwnerPlace& target, ParamKey key) {
		const bool tempo = target.IsMaster() && key == (ParamKey)MixerParam::BPM;
		return !tempo && target.device != &modulator && CanAutomate(target, key);
	}
}
