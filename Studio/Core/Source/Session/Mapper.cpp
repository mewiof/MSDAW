#include "Session/Mapper.h"

#include "Edit/DeviceEdits.h"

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
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		if (!place)
			return false;
		mSeen = param;
		if (place.device->GetModulator()) {
			const std::optional<ParamSpec> spec = mControls.GetSpec(param);
			if (!spec || !edits::CanModulate(mDocument.Get(), mDevice, param))
				return false;
			const std::vector<ModulatorTarget>& targets = place.device->GetModulator()->targets;
			if (std::ranges::find(targets, param, &ModulatorTarget::param) == targets.end())
				mDocument.Apply("Add Target", [&](Draft& draft) { edits::AddTarget(draft, mDevice, param, spec->minimum, spec->maximum); });
			return true;
		}
		if (!edits::CanMap(mDocument.Get(), mDevice, param))
			return false;
		if (mArmed < kMacroCount)
			Map(mArmed, param);
		else
			mOffered = param;
		return true;
	}

	Mapper::Mark Mapper::GetMark(const ParamRef& param) const {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		if (!place)
			return Mark::None;
		if (const Rack* rack = place.device->GetRack()) {
			if (!edits::CanMap(mDocument.Get(), mDevice, param))
				return Mark::None;
			if (mOffered == param)
				return Mark::Offered;
			return std::ranges::find(rack->mappings, param, &Mapping::target) != rack->mappings.end() ? Mark::Mapped : Mark::Open;
		}
		if (!place.device->GetModulator() || !edits::CanModulate(mDocument.Get(), mDevice, param))
			return Mark::None;
		const std::vector<ModulatorTarget>& targets = place.device->GetModulator()->targets;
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
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		const auto isThere = [&](const Mapping& mapping) { return mapping.macro == macro && mapping.target == param; };
		if (!place || std::ranges::any_of(place.device->GetRack()->mappings, isThere))
			return;
		const f64 travel = spec->maximum - spec->minimum;
		const f64 position = travel > 0.0 ? (mControls.GetValue(param) - spec->minimum) / travel : 0.0;
		mDocument.Apply("Map Macro", [&](Draft& draft) { edits::MapMacro(draft, mDevice, macro, param, spec->minimum, spec->maximum, position); });
	}

	void Mapper::Update() {
		if (!mDevice)
			return;
		if (!find::DeviceByID(mDocument.Get(), mDevice)) {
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
