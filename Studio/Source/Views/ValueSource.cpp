#include "Views/ValueSource.h"

#include "Devices/DeviceTypes.h"
#include "Edit/CurveEdits.h"
#include "Edit/DeviceEdits.h"

#include <format>

namespace daw {
	ParamSpec MakeCount(std::string name, f64 minimum, f64 maximum, f64 initial) {
		ParamSpec spec;
		spec.id = std::move(name);
		spec.unit = ParamUnit::Count;
		spec.minimum = minimum;
		spec.maximum = maximum;
		spec.initial = initial;
		return spec;
	}

	ParamSpec MakeChoice(std::string name, std::vector<std::string> choices) {
		ParamSpec spec;
		spec.id = std::move(name);
		spec.unit = ParamUnit::Choice;
		spec.maximum = (f64)choices.size() - 1.0;
		spec.choices = std::move(choices);
		return spec;
	}

	std::optional<f64> ValueSource::Parse(const std::string& text) const {
		f64 value = 0.0;
		return params::Parse(mSpec, text, value) ? std::optional(value) : std::nullopt;
	}

	bool ParamSource::Refresh() {
		if (mWait > 0) {
			--mWait;
			return mThere;
		}
		std::optional<ParamSpec> spec = mSession.GetControls().GetSpec(mParam);
		mThere = spec.has_value();
		if (spec)
			mSpec = std::move(*spec);
		mWait = 24 + (u32)(mParam.key % 13);
		return mThere;
	}

	void ParamSource::FillMenu(std::vector<ui::Widgets::MenuItem>& items) {
		const Project& project = mDocument.Get();
		const auto add = [&](std::string label, bool separated, std::function<void()> select) -> ui::Widgets::MenuItem& {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.separatorBefore = separated;
			if (select)
				item.onSelect = mLife.Guard(std::move(select));
			items.push_back(std::move(item));
			return items.back();
		};
		if (edits::CanAutomate(project, mParam) && mSpec.automatable) {
			add("Show Automation", true, [this] { mStudio.ShowAutomation(mParam); });
			if (IsOverridden())
				add("Restore Automation", false, [this] { mEngine.ClearOverrides(); });
			if (edits::FindCurve(project, mParam))
				add("Delete Automation", false, [this] {
					mDocument.Apply("Delete Automation", [&](Draft& draft) { edits::ClearCurve(draft, mParam); });
				});
		}

		std::vector<const Device*> racks;
		if (const DevicePlace place = find::DeviceByID(project, {mParam.owner.value})) {
			racks.assign(place.racks.rbegin(), place.racks.rend());
		} else if (const ChainPlace chain = find::ChainByID(project, {mParam.owner.value})) {
			const DevicePlace rack = find::DeviceByID(project, chain.rack->id);
			racks.push_back(rack.device);
			racks.insert(racks.end(), rack.racks.rbegin(), rack.racks.rend());
		}
		bool first = true;
		for (const Device* device : racks) {
			if (!edits::CanMap(project, device->id, mParam))
				continue;
			const Rack& rack = *device->GetRack();
			ui::Widgets::MenuItem& item = add(racks.size() > 1 ? std::format("Map to a Macro of {}", GetDeviceTitle(*device)) : "Map to a Macro", std::exchange(first, false), {});
			for (u32 macro = 0; macro < rack.macroCount; ++macro) {
				ui::Widgets::MenuItem choice;
				choice.label = rack.macros[macro].title.empty() ? std::format("Macro {}", macro + 1) : rack.macros[macro].title;
				choice.checked = std::ranges::any_of(rack.mappings, [&](const Mapping& mapping) { return mapping.macro == macro && mapping.target == mParam; });
				choice.onSelect = mLife.Guard([this, id = device->id, macro] {
					const f64 travel = mSpec.maximum - mSpec.minimum;
					const f64 position = travel > 0.0 ? (GetValue() - mSpec.minimum) / travel : 0.0;
					mDocument.Apply("Map Macro", [&](Draft& draft) { edits::MapMacro(draft, id, macro, mParam, mSpec.minimum, mSpec.maximum, position); });
				});
				item.children.push_back(std::move(choice));
			}
			if (std::ranges::any_of(rack.mappings, [&](const Mapping& mapping) { return mapping.target == mParam; }))
				add("Unmap from Macro", false, [this, id = device->id] {
					mDocument.Apply("Unmap Macro", [&](Draft& draft) { edits::Unmap(draft, id, mParam); });
				});
		}
	}

	bool NumberSource::Drag(const void* owner, f64 value) {
		mSet(params::Clamp(mSpec, value), {owner});
		return true;
	}

	bool NumberSource::Set(f64 value, bool wheel) {
		mSet(params::Clamp(mSpec, value), {nullptr, wheel ? std::format("{}", (const void*)this) : std::string()});
		return true;
	}
}
