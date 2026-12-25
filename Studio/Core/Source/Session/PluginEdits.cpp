#include "Session/PluginEdits.h"

#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace daw {
	namespace {
		constexpr f64 kQuietSeconds = 0.6;
		constexpr f64 kSame = 1e-5;
		constexpr f64 kHeldSeconds = 10.0;
		constexpr f64 kWindowSeconds = 1.0;
		constexpr u32 kLooks = 64;

		bool IsSame(f64 a, f64 b) { return std::abs(a - b) < kSame; }
	}

	void PluginEdits::Clear() {
		mKnown.clear();
		mWaiting.clear();
		mMoving.clear();
		mHeld.clear();
		mLearning = {};
		mTouched.reset();
	}

	void PluginEdits::Update(f64 seconds) {
		mSeconds = seconds;
		for (auto& [device, known] : mKnown) {
			if (const PluginInstance* instance = mHost.Find(device); instance && instance->IsEditorOpen())
				known.open = seconds;
		}
		std::vector<PluginHost::Event> events = std::exchange(mWaiting, {});
		const usize waited = events.size();
		for (PluginHost::Event& event : mHost.TakeEvents())
			events.push_back(event);
		if (mDocument.GetDragOwner() != this)
			mMoving.clear();
		const bool busy = mDocument.GetDragOwner() && mDocument.GetDragOwner() != this;
		for (usize i = 0; i < events.size(); ++i) {
			const PluginHost::Event& entry = events[i];
			const PluginEvent& event = entry.event;
			const PluginInstance* instance = mHost.Find(entry.device);
			const u32 index = instance ? instance->FindParam(event.key) : 0;
			switch (event.kind) {
			case PluginEvent::Kind::Loaded:
				OnLoaded(entry.device);
				break;
			case PluginEvent::Kind::Begin:
			case PluginEvent::Kind::Edit:
			case PluginEvent::Kind::End:
				if (i >= waited && !IsInReach(entry.device)) {
					if (event.kind == PluginEvent::Kind::Edit)
						OnMoved(entry.device, index, event.value);
				} else if (busy) {
					mWaiting.push_back(entry);
				} else if (event.kind == PluginEvent::Kind::Begin) {
					OnBegin(entry.device, index, event.value);
				} else if (event.kind == PluginEvent::Kind::Edit) {
					OnEdit(entry.device, index, event.value);
				} else {
					OnEnd(entry.device, index);
				}
				break;
			case PluginEvent::Kind::Values:
				if (const DevicePlace place = find::DeviceByID(mDocument.Get(), entry.device))
					Adopt(*place.device, Reason::Announced);
				Insist(entry.device, Reason::Announced);
				if (ReadValues(entry.device))
					Touch(entry.device);
				break;
			case PluginEvent::Kind::Params:
				ReadValues(entry.device);
				break;
			case PluginEvent::Kind::Touched:
				Touch(entry.device);
				break;
			case PluginEvent::Kind::WantsEditor:
				if (onWantsEditor)
					onWantsEditor(entry.device);
				break;
			case PluginEvent::Kind::Latency:
				break;
			}
		}
		if (seconds - mMoved > kHeldSeconds)
			mHeld.clear();
		if (!mMoving.empty() && mHeld.empty() && seconds - mMoved > kQuietSeconds)
			EndGesture();
		Look();
	}

	bool PluginEdits::ReadValues(DeviceID device) {
		const PluginInstance* instance = mHost.Find(device);
		if (!instance)
			return false;
		Known& known = mKnown[device];
		bool moved = known.values.size() != instance->GetParamCount();
		known.values.resize(instance->GetParamCount());
		known.names.clear();
		for (u32 i = 0; i < instance->GetParamCount(); ++i) {
			const f64 value = instance->GetValue(i);
			const PluginParam& param = instance->GetParams()[i];
			moved |= param.IsKnob() && !IsSame(value, known.values[i].value);
			known.values[i].value = value;
			known.names.push_back({param.key, param.legacyName});
		}
		return moved;
	}

	void PluginEdits::OnLoaded(DeviceID device) {
		const PluginInstance* instance = mHost.Find(device);
		const DevicePlace place = find::DeviceByID(mDocument.Get(), device);
		if (!instance || !place)
			return;
		ReadValues(device);
		const Plugin& plugin = *place.device->GetPlugin();
		const TrackID track = place.track->id;
		const bool isNew = !plugin.state->latest;
		const bool makesNotes = isNew && instance->HasNoteOutput() && !instance->HasAudioOutput();
		const bool waits = !plugin.legacyPanel.empty() || !plugin.legacyValues.empty() || !place.track->unresolved.empty();
		mDocument.Rewrite([&](Draft& draft) {
			const DevicePlace current = find::DeviceByID(draft.Get(), device);
			if (!current)
				return;
			if (current.device->GetPlugin()->ref != instance->GetRef() || makesNotes) {
				Plugin& edited = *draft.EditDevice(device)->GetPlugin();
				edited.ref = instance->GetRef();
				edited.makesNotes |= makesNotes;
			}
			BindPluginParams(draft, device, mKnown[device].names);
			if (waits) {
				ResolveCurves(draft, track, [&](DeviceID id) -> const std::vector<PluginParamName>* {
					const auto found = mKnown.find(id);
					return found != mKnown.end() && mHost.Find(id) ? &found->second.names : nullptr;
				});
			}
		});
	}

	void PluginEdits::Remember(const ParamRef& param) {
		const DeviceID device = {param.owner.value};
		const PluginInstance* instance = mHost.Find(device);
		const auto known = mKnown.find(device);
		const Ref<Project>& base = mDocument.GetHistory().GetGestureBase();
		if (!instance || known == mKnown.end() || edits::GetParam(*base, param))
			return;
		if (const u32 index = instance->FindParam(param.key); index < known->second.values.size())
			mDocument.AmendBase([&](Draft& draft) { edits::SetParam(draft, param, known->second.values[index].value); });
	}

	void PluginEdits::OnBegin(DeviceID device, u32 index, f64 value) {
		const auto known = mKnown.find(device);
		if (known == mKnown.end() || index >= known->second.values.size())
			return;
		known->second.values[index].value = value;
		if (mHeld.empty())
			EndGesture();
		mHeld.push_back({device, index});
		mMoved = mSeconds;
	}

	void PluginEdits::OnEdit(DeviceID device, u32 index, f64 value) {
		PluginInstance* instance = mHost.Find(device);
		const auto known = mKnown.find(device);
		// owner of place
		const Ref<Project> before = mDocument.GetRef();
		const DevicePlace place = find::DeviceByID(*before, device);
		if (!instance || !place || known == mKnown.end() || index >= known->second.values.size())
			return;
		const PluginParam& info = instance->GetParams()[index];
		const ParamRef param = {device, info.key, info.name};
		if (!info.IsKnob()) {
			if (!instance->AppliesEdits())
				instance->SetValue(info.key, value);
			known->second.values[index].value = value;
			Touch(device);
			return;
		}
		mTouched = param;
		switch (mEngine.GetDriver(param)) {
		case ParamDriver::Macro:
		case ParamDriver::Modulator:
			mEngine.SetApplied(device, index, std::numeric_limits<f64>::quiet_NaN());
			mHost.Forget(device, index);
			return;
		case ParamDriver::Automation:
			mEngine.Override(param);
			break;
		default:
			break;
		}

		const auto moving = std::find_if(mMoving.begin(), mMoving.end(), [&](const auto& entry) { return entry.first == param; });
		if (moving == mMoving.end()) {
			if (!mMoving.empty() && mHeld.empty())
				EndGesture();
			Remember(param);
			if (mMoving.empty())
				mLabel = std::format("{}: {}", GetDeviceTitle(*place.device), info.name);
			mMoving.push_back({param, value});
		} else {
			moving->second = value;
		}
		mMoved = mSeconds;
		mDocument.Drag(this, mLabel, [&](Draft& draft) {
			for (const auto& [entry, wanted] : mMoving) {
				edits::SetParam(draft, entry, wanted);
				if (entry.owner == OwnerID(mLearning))
					edits::AddPanelControl(draft, mLearning, entry.key);
			}
		});
		known->second.values[index] = {value, false};
		if (instance->AppliesEdits())
			mEngine.SetApplied(device, index, value);
	}

	void PluginEdits::OnEnd(DeviceID device, u32 index) {
		std::erase(mHeld, std::pair(device, index));
		if (mHeld.empty())
			EndGesture();
	}

	void PluginEdits::OnMoved(DeviceID device, u32 index, f64 value) {
		PluginInstance* instance = mHost.Find(device);
		const auto known = mKnown.find(device);
		if (!instance || known == mKnown.end() || index >= known->second.values.size())
			return;
		known->second.values[index].value = value;
		if (const DevicePlace place = find::DeviceByID(mDocument.Get(), device))
			Adopt(*place.device, Reason::Announced);
		Insist(device, Reason::Announced);
		const PluginParam& param = instance->GetParams()[index];
		if (!instance->AppliesEdits() && mEngine.GetDriver({device, param.key, param.name}) == ParamDriver::None)
			instance->SetValue(param.key, value);
	}

	bool PluginEdits::IsInReach(DeviceID device) const {
		const auto known = mKnown.find(device);
		return known != mKnown.end() && mSeconds - known->second.open < kWindowSeconds;
	}

	void PluginEdits::Touch(DeviceID device) {
		if (IsInReach(device))
			mDocument.Touch();
	}

	void PluginEdits::EndGesture() {
		if (mDocument.GetDragOwner() == this)
			mDocument.EndDrag();
		mMoving.clear();
	}

	std::optional<f64> PluginEdits::GetTold(DeviceID device, const PluginInstance& instance, u32 index) const {
		return instance.AppliesEdits() ? mEngine.GetApplied(device, index) : mHost.GetShown(device, index);
	}

	bool PluginEdits::HasMoved(Known::Value& known, f64 told, f64 now, Reason reason) {
		if (IsSame(now, told)) {
			known = {now, true};
			return false;
		}
		if (reason == Reason::Announced || (known.confirmed && (reason == Reason::Saving || IsSame(known.candidate, now))))
			return true;
		known.candidate = now;
		return false;
	}

	void PluginEdits::Adopt(const Device& device, Reason reason) {
		const PluginInstance* instance = mHost.Find(device.id);
		const auto known = mKnown.find(device.id);
		if (!instance || known == mKnown.end())
			return;
		std::vector<PluginParamValue> changed;
		for (const PluginParamValue& stored : device.GetPlugin()->values) {
			const ParamRef param = {device.id, stored.key, {}};
			const u32 index = instance->FindParam(stored.key);
			const bool moving = std::any_of(mMoving.begin(), mMoving.end(), [&](const auto& entry) { return entry.first == param; });
			if (index >= known->second.values.size() || moving || mEngine.GetDriver(param) != ParamDriver::None)
				continue;
			const std::optional<f64> told = GetTold(device.id, *instance, index);
			if (!told || !IsSame(*told, stored.value))
				continue;
			const f64 now = instance->GetValue(index);
			if (HasMoved(known->second.values[index], stored.value, now, reason))
				changed.push_back({stored.key, now});
		}
		if (changed.empty())
			return;
		const DeviceID id = device.id;
		mDocument.Rewrite([&](Draft& draft) {
			for (const PluginParamValue& value : changed) {
				if (edits::GetParam(draft.Get(), {id, value.key, {}}))
					edits::SetParam(draft, {id, value.key, {}}, value.value);
			}
		});
		Touch(id);
	}

	void PluginEdits::Insist(DeviceID device, Reason reason) {
		const PluginInstance* instance = mHost.Find(device);
		const auto known = mKnown.find(device);
		if (!instance || known == mKnown.end())
			return;
		mEngine.GetRuntime().VisitDriven([&](const ParamRef& param, f64) {
			const u32 index = param.owner == OwnerID(device) ? instance->FindParam(param.key) : instance->GetParamCount();
			if (index >= known->second.values.size())
				return;
			const std::optional<f64> told = GetTold(device, *instance, index);
			const f64 now = instance->GetValue(index);
			if (!told || !std::isfinite(*told) || !HasMoved(known->second.values[index], *told, now, reason))
				return;
			known->second.values[index] = {now, false};
			mEngine.SetApplied(device, index, std::numeric_limits<f64>::quiet_NaN());
			mHost.Forget(device, index);
		});
	}

	void PluginEdits::Sync() {
		EndGesture();
		const Ref<Project> project = mDocument.GetRef();
		const auto visit = [&](const Track& track) {
			find::ForEachDevice(track.devices, [&](const Device& device) {
				if (device.GetPlugin())
					Adopt(device, Reason::Saving);
			});
		};
		find::ForEachTrack(project->tracks, [&](const Track& track, u32) { visit(track); });
		visit(*project->master);
	}

	void PluginEdits::Look() {
		std::erase_if(mKnown, [&](const auto& entry) { return !mHost.Find(entry.first); });
		if (mKnown.empty())
			return;
		mTurn = (mTurn + 1) % mKnown.size();
		auto& [id, known] = *std::next(mKnown.begin(), (std::ptrdiff_t)mTurn);
		const DevicePlace place = find::DeviceByID(mDocument.Get(), id);
		const PluginInstance& instance = *mHost.Find(id);
		if (!place)
			return;
		Adopt(*place.device, Reason::Looked);
		Insist(id, Reason::Looked);
		for (u32 i = 0; i < std::min(kLooks, instance.GetParamCount()); ++i) {
			known.cursor = (known.cursor + 1) % instance.GetParamCount();
			const ParamKey key = instance.GetParams()[known.cursor].key;
			if (known.cursor < known.values.size() && !edits::GetParam(mDocument.Get(), {id, key, {}}))
				known.values[known.cursor].value = instance.GetValue(known.cursor);
		}
	}
}
