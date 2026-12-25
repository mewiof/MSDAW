#include "Session/Mapper.h"

#include "Edit/DeviceEdits.h"
#include "Edit/ParamRules.h"

namespace daw {
	void Mapper::Start(DeviceID device) {
		Stop();
		mDevice = device;
		mSeen = mControls.GetLastEdited();
	}

	void Mapper::Stop() {
		mDevice = {};
		mOffered = {};
		mArmed = kMacroCount;
	}

	bool Mapper::Offer(const ParamRef& param) {
		const Device* device = mControls.Find(mDevice).device;
		if (!device)
			return false;
		mSeen = param;
		const OwnerPlace target = mControls.Find(param.owner);
		if (device->GetModulator()) {
			const std::optional<ParamSpec> spec = mControls.GetSpec(param);
			if (!spec || !edits::CanModulate(*device, target, param.key))
				return false;
			const std::vector<ModulatorTarget>& targets = device->GetModulator()->targets;
			if (std::ranges::find(targets, param, &ModulatorTarget::param) == targets.end())
				mDocument.Apply("Add Target", [&](Draft& draft) { edits::AddTarget(draft, mDevice, param, spec->minimum, spec->maximum); });
			return true;
		}
		if (!edits::CanMap(*device, target, param.key))
			return false;
		if (mArmed < kMacroCount)
			Map(mArmed, param);
		else
			mOffered = param;
		return true;
	}

	Mapper::Mark Mapper::GetMark(const ParamRef& param) const {
		const Device* device = mControls.Find(mDevice).device;
		if (!device)
			return Mark::None;
		const OwnerPlace target = mControls.Find(param.owner);
		if (const Rack* rack = device->GetRack()) {
			if (!edits::CanMap(*device, target, param.key))
				return Mark::None;
			if (mOffered == param)
				return Mark::Offered;
			return std::ranges::find(rack->mappings, param, &Mapping::target) != rack->mappings.end() ? Mark::Mapped : Mark::Open;
		}
		if (!device->GetModulator() || !edits::CanModulate(*device, target, param.key))
			return Mark::None;
		const std::vector<ModulatorTarget>& targets = device->GetModulator()->targets;
		return std::ranges::find(targets, param, &ModulatorTarget::param) != targets.end() ? Mark::Mapped : Mark::Open;
	}

	void Mapper::PressMacro(u32 macro) {
		if (mOffered.owner)
			Map(macro, std::exchange(mOffered, {}));
		else
			mArmed = macro == mArmed ? kMacroCount : macro;
	}

	void Mapper::Map(u32 macro, const ParamRef& param) {
		const std::optional<ParamSpec> spec = mControls.GetSpec(param);
		if (!spec)
			return;
		const Device* device = mControls.Find(mDevice).device;
		const auto isThere = [&](const Mapping& mapping) { return mapping.macro == macro && mapping.target == param; };
		if (!device || std::ranges::any_of(device->GetRack()->mappings, isThere))
			return;
		const f64 travel = spec->maximum - spec->minimum;
		const f64 position = travel > 0.0 ? (mControls.GetValue(param) - spec->minimum) / travel : 0.0;
		mDocument.Apply("Map Macro", [&](Draft& draft) { edits::MapMacro(draft, mDevice, macro, param, spec->minimum, spec->maximum, position); });
	}

	void Mapper::Update() {
		if (!mDevice)
			return;
		if (!mControls.Find(mDevice).device) {
			Stop();
			return;
		}
		if (mControls.GetLastEdited() == mSeen || mDocument.GetDragOwner())
			return;
		mSeen = mControls.GetLastEdited();
		if (mSeen.owner)
			Offer(ParamRef(mSeen));
	}
}
