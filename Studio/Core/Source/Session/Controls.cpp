#include "Session/Controls.h"

#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"

#include <format>

namespace daw {
	std::optional<ParamSpec> Controls::GetSpec(const ParamRef& param) const {
		if (const ParamSpec* spec = edits::FindSpec(mDocument.Get(), param))
			return *spec;
		const DeviceID device = {param.owner.value};
		const PluginInstance* instance = mHost.Find(device);
		const u32 index = instance ? instance->FindParam(param.key) : 0;
		if (!instance || index == instance->GetParamCount()) {
			const DevicePlace place = find::DeviceByID(mDocument.Get(), device);
			if (instance || !place || !place.device->GetPlugin())
				return std::nullopt;
			ParamSpec spec;
			spec.key = param.key;
			spec.id = param.name;
			return spec;
		}
		const PluginParam& info = instance->GetParams()[index];
		ParamSpec spec;
		spec.key = param.key;
		spec.id = info.name;
		spec.initial = info.initial;
		spec.automatable = info.IsKnob();
		return spec;
	}

	std::string Controls::GetName(const ParamRef& param) const {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), {param.owner.value});
		if (place && place.device->GetRack() && param.key < kMacroCount && !place.device->GetRack()->macros[param.key].title.empty())
			return place.device->GetRack()->macros[param.key].title;
		const std::optional<ParamSpec> spec = GetSpec(param);
		return spec ? spec->GetLabel() : param.name;
	}

	std::string Controls::Describe(const ParamRef& param) const {
		const std::string name = GetName(param);
		if (const Track* track = find::TrackByID(mDocument.Get(), {param.owner.value}))
			return std::format("{}: {}", track->name, name);
		if (const ChainPlace place = find::ChainByID(mDocument.Get(), {param.owner.value}))
			return std::format("{}: {}", place.chain->name, name);
		if (const DevicePlace place = find::DeviceByID(mDocument.Get(), {param.owner.value}))
			return std::format("{}: {}", GetDeviceTitle(*place.device), name);
		return name;
	}

	std::vector<ParamRef> Controls::List(OwnerID owner) const {
		const Project& project = mDocument.Get();
		std::vector<ParamRef> list;
		const auto add = [&](const ParamSpec& spec) { list.push_back({owner, spec.key, spec.id}); };
		if (const Track* track = find::TrackByID(project, {owner.value})) {
			add(GetMixerSpec(MixerParam::Volume));
			add(GetMixerSpec(MixerParam::Pan));
			if (track->IsMaster())
				add(GetMixerSpec(MixerParam::BPM));
		} else if (find::ChainByID(project, {owner.value})) {
			add(GetMixerSpec(MixerParam::Volume));
			add(GetMixerSpec(MixerParam::Pan));
		} else if (const DevicePlace place = find::DeviceByID(project, {owner.value})) {
			if (const PluginInstance* instance = mHost.Find(place.device->id)) {
				for (const PluginParam& param : instance->GetParams()) {
					if (param.IsKnob())
						list.push_back({owner, param.key, param.name});
				}
			} else if (const DeviceType* type = FindDeviceType(place.device->type)) {
				const Rack* rack = place.device->GetRack();
				for (const ParamSpec& spec : type->params) {
					if (!rack || spec.key < rack->macroCount)
						add(spec);
				}
			}
		}
		return list;
	}

	std::string Controls::Format(const ParamRef& param, f64 value) const {
		if (const ParamSpec* spec = edits::FindSpec(mDocument.Get(), param))
			return params::Format(*spec, value);
		if (const PluginInstance* instance = mHost.Find({param.owner.value})) {
			if (const u32 index = instance->FindParam(param.key); index < instance->GetParamCount()) {
				if (const std::optional<std::string> text = instance->Format(index, value))
					return *text;
			}
		}
		return std::format("{:.1f} %", value * 100.0);
	}

	std::optional<f64> Controls::Parse(const ParamRef& param, const std::string& text) const {
		if (const ParamSpec* spec = edits::FindSpec(mDocument.Get(), param)) {
			f64 value = 0.0;
			return params::Parse(*spec, text, value) ? std::optional(value) : std::nullopt;
		}
		if (PluginInstance* instance = mHost.Find({param.owner.value})) {
			if (const u32 index = instance->FindParam(param.key); index < instance->GetParamCount()) {
				if (const std::optional<f64> value = instance->Parse(index, text))
					return value;
			}
		}
		ParamSpec percent;
		percent.unit = ParamUnit::Percent;
		percent.maximum = 100.0;
		f64 value = 0.0;
		return params::Parse(percent, text, value) ? std::optional(value / 100.0) : std::nullopt;
	}

	f64 Controls::GetValue(const ParamRef& param) const {
		if (const std::optional<f64> stored = edits::GetParam(mDocument.Get(), param))
			return *stored;
		if (const PluginInstance* instance = mHost.Find({param.owner.value})) {
			if (const u32 index = instance->FindParam(param.key); index < instance->GetParamCount())
				return instance->GetValue(index);
		}
		return 0.0;
	}

	bool Controls::Prepare(const ParamRef& param) {
		switch (mEngine.GetDriver(param)) {
		case ParamDriver::Macro:
		case ParamDriver::Modulator:
			return false;
		case ParamDriver::Automation:
			mEngine.Override(param);
			break;
		default:
			break;
		}
		mLast = param;
		return true;
	}

	bool Controls::Drag(const void* owner, const ParamRef& param, f64 value) {
		if (!Prepare(param))
			return false;
		if (mDocument.GetDragOwner() != owner) {
			mDocument.EndDrag();
			mPlugins.Remember(param);
		}
		mDocument.Drag(owner, Describe(param), [&](Draft& draft) { edits::SetParam(draft, param, value); });
		return true;
	}

	bool Controls::Set(const ParamRef& param, f64 value, bool wheel) {
		if (!Prepare(param))
			return false;
		mDocument.EndDrag();
		mPlugins.Remember(param);
		mDocument.Apply(Describe(param), [&](Draft& draft) { edits::SetParam(draft, param, value); }, wheel ? std::format("{}/{}", param.owner.value, param.key) : std::string());
		return true;
	}

	std::vector<Controls::Turn> Controls::Prepare(const std::vector<Turn>& turns) {
		std::vector<Turn> free;
		for (const Turn& turn : turns) {
			if (Prepare(turn.param))
				free.push_back(turn);
		}
		if (!free.empty())
			mLast = free.front().param;
		return free;
	}

	bool Controls::Drag(const void* owner, const std::string& label, const std::vector<Turn>& turns) {
		const std::vector<Turn> free = Prepare(turns);
		if (free.empty())
			return false;
		if (mDocument.GetDragOwner() != owner) {
			mDocument.EndDrag();
			for (const Turn& turn : free)
				mPlugins.Remember(turn.param);
		}
		mDocument.Drag(owner, label, [&](Draft& draft) {
			for (const Turn& turn : free)
				edits::SetParam(draft, turn.param, turn.value);
		});
		return true;
	}

	bool Controls::Set(const std::string& label, const std::vector<Turn>& turns, bool wheel) {
		const std::vector<Turn> free = Prepare(turns);
		if (free.empty())
			return false;
		mDocument.EndDrag();
		std::string key;
		for (const Turn& turn : free) {
			mPlugins.Remember(turn.param);
			key += std::format("{}/{} ", turn.param.owner.value, turn.param.key);
		}
		mDocument.Apply(label, [&](Draft& draft) {
			for (const Turn& turn : free)
				edits::SetParam(draft, turn.param, turn.value);
		}, wheel ? key : std::string());
		return true;
	}

	bool Controls::Reset(const ParamRef& param) {
		const std::optional<ParamSpec> spec = GetSpec(param);
		return spec && Set(param, spec->initial);
	}

	void Controls::Update() {
		if (mPlugins.GetLastTouched() == mTouched)
			return;
		mTouched = mPlugins.GetLastTouched();
		if (mTouched.owner)
			mLast = mTouched;
	}
}
