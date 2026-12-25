#include "Session/Controls.h"

#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"
#include "Edit/ParamRules.h"

#include <format>

namespace daw {
	OwnerPlace Controls::Find(OwnerID owner) const {
		if (mOwners.GetProject() != mDocument.GetRef())
			mOwners = OwnerIndex(mDocument.GetRef());
		return mOwners.Find(owner);
	}

	Controls::PluginKnob Controls::FindKnob(const ParamRef& param) const {
		PluginInstance* instance = mHost.Find({param.owner.value});
		const u32 index = instance ? instance->FindParam(param.key) : 0;
		return instance && index < instance->GetParamCount() ? PluginKnob{instance, index} : PluginKnob();
	}

	std::optional<ParamSpec> Controls::GetSpec(const ParamRef& param) const {
		const OwnerPlace owner = Find(param.owner);
		if (const ParamSpec* spec = edits::FindSpec(owner, param.key))
			return *spec;
		ParamSpec spec;
		spec.key = param.key;
		if (const PluginKnob knob = FindKnob(param)) {
			spec.id = knob.GetInfo().name;
			spec.initial = knob.GetInfo().initial;
			spec.automatable = knob.GetInfo().IsKnob();
			return spec;
		}
		if (!owner.device || !owner.device->GetPlugin() || mHost.Find(owner.device->id))
			return std::nullopt;
		spec.id = param.name;
		return spec;
	}

	std::string Controls::GetName(const ParamRef& param) const {
		const OwnerPlace owner = Find(param.owner);
		if (const Rack* rack = owner.device ? owner.device->GetRack() : nullptr; rack && param.key < kMacroCount && !rack->macros[param.key].title.empty())
			return rack->macros[param.key].title;
		if (const ParamSpec* spec = edits::FindSpec(owner, param.key))
			return spec->GetLabel();
		const PluginKnob knob = FindKnob(param);
		return knob ? knob.GetInfo().name : param.name;
	}

	std::string Controls::Describe(const ParamRef& param) const {
		const std::string name = GetName(param);
		const OwnerPlace owner = Find(param.owner);
		if (!owner)
			return name;
		return std::format("{}: {}", owner.device ? GetDeviceTitle(*owner.device) : owner.chain ? owner.chain->name : owner.track->name, name);
	}

	std::vector<ParamRef> Controls::List(OwnerID id) const {
		std::vector<ParamRef> list;
		const OwnerPlace owner = Find(id);
		if (const PluginInstance* instance = owner.device ? mHost.Find(owner.device->id) : nullptr) {
			for (const PluginParam& param : instance->GetParams()) {
				if (param.IsKnob())
					list.push_back({id, param.key, param.name});
			}
			return list;
		}
		const Rack* rack = owner.device ? owner.device->GetRack() : nullptr;
		for (ParamKey key = 0; !rack || key < rack->macroCount; ++key) {
			const ParamSpec* spec = edits::FindSpec(owner, key);
			if (!spec)
				break;
			list.push_back({id, key, spec->id});
		}
		return list;
	}

	std::string Controls::Format(const ParamRef& param, f64 value) const {
		if (const ParamSpec* spec = edits::FindSpec(Find(param.owner), param.key))
			return params::Format(*spec, value);
		if (const PluginKnob knob = FindKnob(param)) {
			if (const std::optional<std::string> text = knob.instance->Format(knob.index, value))
				return *text;
		}
		return std::format("{:.1f} %", value * 100.0);
	}

	std::optional<f64> Controls::Parse(const ParamRef& param, const std::string& text) const {
		f64 value = 0.0;
		if (const ParamSpec* spec = edits::FindSpec(Find(param.owner), param.key))
			return params::Parse(*spec, text, value) ? std::optional(value) : std::nullopt;
		if (const PluginKnob knob = FindKnob(param)) {
			if (const std::optional<f64> parsed = knob.instance->Parse(knob.index, text))
				return parsed;
		}
		ParamSpec percent;
		percent.unit = ParamUnit::Percent;
		percent.maximum = 100.0;
		return params::Parse(percent, text, value) ? std::optional(value / 100.0) : std::nullopt;
	}

	f64 Controls::GetValue(const ParamRef& param) const {
		if (const std::optional<f64> stored = edits::GetParam(mDocument.Get(), Find(param.owner), param.key))
			return *stored;
		const PluginKnob knob = FindKnob(param);
		return knob ? knob.instance->GetValue(knob.index) : 0.0;
	}

	bool Controls::IsTempoAutomated(const ParamRef& param) const {
		const Track& master = *mDocument.Get().master;
		return param.owner == OwnerID(master.id) && param.key == (ParamKey)MixerParam::BPM && find::CurveByKey(master.curves, param.key);
	}

	f64 Controls::GetLive(const ParamRef& param) const {
		if (IsTempoAutomated(param))
			return MakeTempoMap(mDocument.Get()).GetBPM(mEngine.GetBeat());
		const std::optional<f64> driven = mEngine.GetDriven(param);
		return driven ? *driven : GetValue(param);
	}

	ParamDriver Controls::GetDriver(const ParamRef& param) const {
		return IsTempoAutomated(param) ? ParamDriver::Automation : mEngine.GetDriver(param);
	}

	bool Controls::Prepare(const ParamRef& param) {
		if (IsTempoAutomated(param))
			return false;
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
		++mEdits;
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

	void Controls::Remember(const std::vector<Turn>& turns) {
		std::vector<ParamRef> params;
		for (const Turn& turn : turns)
			params.push_back(turn.param);
		mPlugins.Remember(params);
	}

	bool Controls::Drag(const void* owner, const std::string& label, const std::vector<Turn>& turns) {
		const std::vector<Turn> free = Prepare(turns);
		if (free.empty())
			return false;
		if (mDocument.GetDragOwner() != owner) {
			mDocument.EndDrag();
			Remember(free);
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
		Remember(free);
		std::string key;
		for (const Turn& turn : free)
			key += std::format("{}/{} ", turn.param.owner.value, turn.param.key);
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
		if (const std::optional<ParamRef> touched = mPlugins.TakeTouched()) {
			mLast = *touched;
			++mEdits;
		}
	}
}
