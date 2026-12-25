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

		bool IsStored(const Device& device, ParamKey key) {
			return std::ranges::binary_search(device.GetPlugin()->values, key, {}, &PluginParamValue::key);
		}
	}

	void PluginEdits::Clear() {
		mKnown.clear();
		mWaiting.clear();
		mSearched = nullptr;
		mFound.clear();
		mRemembered.clear();
		mMoving.clear();
		mTaught.clear();
		mUncommitted = false;
		mHeld.clear();
		mLearning = {};
		mTouched.reset();
	}

	PluginEdits::Knob PluginEdits::FindKnob(DeviceID device, ParamKey key) {
		PluginInstance* instance = mHost.Find(device);
		const auto known = mKnown.find(device);
		if (!instance || known == mKnown.end())
			return {};
		const u32 index = instance->FindParam(key);
		const auto value = known->second.values.find(key);
		return index < instance->GetParamCount() && value != known->second.values.end() ? Knob{instance, &value->second, index} : Knob();
	}

	const Device* PluginEdits::FindDevice(DeviceID device) {
		if (mSearched != mDocument.GetRef()) {
			mSearched = mDocument.GetRef();
			mFound.clear();
		}
		const auto [entry, isNew] = mFound.try_emplace(device, nullptr);
		if (isNew)
			entry->second = find::DeviceByID(*mSearched, device).device;
		return entry->second;
	}

	void PluginEdits::Update(f64 seconds) {
		mSeconds = seconds;
		RememberDriven();
		for (auto& [device, known] : mKnown) {
			if (const PluginInstance* instance = mHost.Find(device); instance && instance->IsEditorOpen())
				known.open = seconds;
		}
		std::vector<PluginHost::Event> events = std::exchange(mWaiting, {});
		const usize waited = events.size();
		for (PluginHost::Event& event : mHost.TakeEvents())
			events.push_back(event);
		if (mDocument.GetDragOwner() != this) {
			mMoving.clear();
			mTaught.clear();
		}
		const bool busy = mDocument.GetDragOwner() && mDocument.GetDragOwner() != this;
		std::unordered_map<DeviceID, Values> moved;
		bool ended = false;
		for (usize i = 0; i < events.size(); ++i) {
			const PluginHost::Event& entry = events[i];
			const PluginEvent& event = entry.event;
			switch (event.kind) {
			case PluginEvent::Kind::Loaded:
				OnLoaded(entry.device);
				break;
			case PluginEvent::Kind::Begin:
			case PluginEvent::Kind::Edit:
			case PluginEvent::Kind::End:
				if (i >= waited && !IsInReach(entry.device)) {
					if (event.kind == PluginEvent::Kind::Edit)
						moved[entry.device][event.key] = event.value;
				} else if (busy) {
					mWaiting.push_back(entry);
				} else if (event.kind == PluginEvent::Kind::Begin) {
					OnBegin(entry.device, event.key, event.value);
				} else if (event.kind == PluginEvent::Kind::Edit) {
					OnEdit(entry.device, event.key, event.value);
				} else {
					std::erase(mHeld, std::pair(entry.device, event.key));
					ended = true;
				}
				break;
			case PluginEvent::Kind::Values:
				Adopt(entry.device, Reason::Announced);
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
		for (const auto& [device, values] : moved)
			OnMoved(device, values);
		Commit();
		// a closed window can't end its gesture
		std::erase_if(mHeld, [&](const auto& held) { return seconds - mMoved > kHeldSeconds || !IsInReach(held.first); });
		if (mHeld.empty() && (ended || seconds - mMoved > kQuietSeconds))
			EndGesture();
		Look();
	}

	bool PluginEdits::ReadValues(DeviceID device) {
		const PluginInstance* instance = mHost.Find(device);
		if (!instance)
			return false;
		Known& known = mKnown[device];
		bool moved = known.names.size() != instance->GetParamCount();
		known.names.clear();
		for (u32 i = 0; i < instance->GetParamCount(); ++i) {
			const f64 value = instance->GetValue(i);
			const PluginParam& param = instance->GetParams()[i];
			const f64 before = std::exchange(known.values[param.key].value, value);
			moved |= param.IsKnob() && !IsSame(value, before);
			known.names.push_back({param.key, param.legacyName});
		}
		return moved;
	}

	void PluginEdits::OnLoaded(DeviceID device) {
		const PluginInstance* instance = mHost.Find(device);
		const Device* loaded = FindDevice(device);
		if (!instance || !loaded)
			return;
		ReadValues(device);
		const bool makesNotes = !loaded->GetPlugin()->state->latest && instance->HasNoteOutput() && !instance->HasAudioOutput();
		const auto getNames = [&](DeviceID id) -> const std::vector<PluginParamName>* {
			const auto found = mKnown.find(id);
			return found != mKnown.end() && mHost.Find(id) ? &found->second.names : nullptr;
		};
		mDocument.Rewrite([&](Draft& draft) {
			const DevicePlace place = find::DeviceByID(draft.Get(), device);
			if (!place)
				return;
			const TrackID track = place.track->id;
			if (place.device->GetPlugin()->ref != instance->GetRef() || makesNotes) {
				Plugin& edited = *draft.EditDevice(device)->GetPlugin();
				edited.ref = instance->GetRef();
				edited.makesNotes |= makesNotes;
			}
			BindPluginParams(draft, device, mKnown[device].names);
			ResolveCurves(draft, track, getNames);
		});
	}

	void PluginEdits::Remember(const std::vector<ParamRef>& params) {
		for (const ParamRef& param : params) {
			const DeviceID device = {param.owner.value};
			// known values can be old (read in turns)
			if (const Knob knob = FindKnob(device, param.key))
				Remember(device, param.key, mEngine.GetDriver(param) == ParamDriver::None ? knob.instance->GetValue(knob.index) : knob.known->value);
		}
		StoreRemembered();
	}

	void PluginEdits::Remember(DeviceID device, ParamKey key, f64 value) {
		const Device* place = FindDevice(device);
		if (!place || IsStored(*place, key))
			return;
		DeviceValues& entry = mRemembered[device];
		entry.state = place->GetPlugin()->state;
		entry.values.try_emplace(key, value);
	}

	// without a stored value the knob stays where automation/macros/modulators left it
	void PluginEdits::RememberDriven() {
		const PlanCompiler& runtime = mEngine.GetRuntime();
		if (std::exchange(mSerial, runtime.GetSerial()) == runtime.GetSerial())
			return;
		runtime.VisitDriven([&](const ParamRef& param, f64) {
			const DeviceID device = {param.owner.value};
			if (const Knob knob = FindKnob(device, param.key))
				Remember(device, param.key, knob.known->value);
		});
		StoreRemembered();
	}

	// in all versions, the history can be entered anywhere
	void PluginEdits::StoreRemembered() {
		if (mRemembered.empty())
			return;
		mDocument.Rewrite([&](Draft& draft) {
			for (const auto& [device, entry] : mRemembered)
				Store(draft, device, entry, false);
		});
		mRemembered.clear();
	}

	void PluginEdits::Store(Draft& draft, DeviceID device, const DeviceValues& entry, bool replace) {
		const DevicePlace place = find::DeviceByID(draft.Get(), device);
		if (!place || place.device->GetPlugin()->state != entry.state)
			return;
		const std::vector<PluginParamValue>& stored = place.device->GetPlugin()->values;
		std::vector<PluginParamValue> merged;
		merged.reserve(stored.size() + entry.values.size());
		bool changed = false;
		auto at = stored.begin();
		for (const auto& [key, value] : entry.values) {
			for (; at != stored.end() && at->key < key; ++at)
				merged.push_back(*at);
			const bool exists = at != stored.end() && at->key == key;
			const bool stays = exists && (!replace || IsSame(at->value, value));
			merged.push_back(stays ? *at : PluginParamValue{key, value});
			changed |= !stays;
			at += exists;
		}
		merged.insert(merged.end(), at, stored.end());
		if (changed)
			draft.EditDevice(device)->GetPlugin()->values = std::move(merged);
	}

	void PluginEdits::OnBegin(DeviceID device, ParamKey key, f64 value) {
		const Knob knob = FindKnob(device, key);
		if (!knob)
			return;
		knob.known->value = value;
		if (mHeld.empty() && mMoved != mSeconds)
			EndGesture();
		mHeld.push_back({device, key});
		mMoved = mSeconds;
	}

	void PluginEdits::OnEdit(DeviceID id, ParamKey key, f64 value) {
		const Knob knob = FindKnob(id, key);
		if (!knob || !FindDevice(id))
			return;
		PluginInstance& instance = *knob.instance;
		const PluginParam& info = instance.GetParams()[knob.index];
		const ParamRef param = {id, key, info.name};
		if (!info.IsKnob()) {
			if (!instance.AppliesEdits())
				instance.SetValue(key, value);
			knob.known->value = value;
			Touch(id);
			return;
		}
		mTouched = param;
		switch (mEngine.GetDriver(param)) {
		case ParamDriver::Macro:
		case ParamDriver::Modulator:
			mEngine.SetApplied(id, knob.index, std::numeric_limits<f64>::quiet_NaN());
			mHost.Forget(id, knob.index);
			return;
		case ParamDriver::Automation:
			mEngine.Override(param);
			break;
		default:
			break;
		}

		// plugins report a preset as many edits in 1 frame
		if (!IsMoving(id, key) && mHeld.empty() && mMoved != mSeconds)
			EndGesture();
		const Device& device = *FindDevice(id);
		const std::vector<ParamKey>& panel = device.GetPlugin()->panel;
		if (mMoving.empty())
			mLabel = std::format("{}: {}", GetDeviceTitle(device), info.name);
		DeviceValues& moving = mMoving[id];
		moving.state = device.GetPlugin()->state;
		if (moving.values.insert_or_assign(key, value).second) {
			Remember(id, key, knob.known->value);
			if (id == mLearning && std::ranges::find(panel, key) == panel.end())
				mTaught.push_back(param);
		}
		mMoved = mSeconds;
		mUncommitted = true;
		*knob.known = {value};
		instance.ReadAnswer(knob.index, value);
		if (instance.AppliesEdits())
			mEngine.SetApplied(id, knob.index, value);
	}

	void PluginEdits::OnMoved(DeviceID device, const Values& values) {
		for (const auto& [key, value] : values) {
			if (const Knob knob = FindKnob(device, key))
				knob.known->value = value;
		}
		Adopt(device, Reason::Announced);
		Insist(device, Reason::Announced);
		PluginInstance* instance = mHost.Find(device);
		if (!instance || instance->AppliesEdits())
			return;
		for (const auto& [key, value] : values) {
			if (mEngine.GetDriver({device, key, {}}) == ParamDriver::None)
				instance->SetValue(key, value);
		}
	}

	bool PluginEdits::IsInReach(DeviceID device) const {
		const auto known = mKnown.find(device);
		return known != mKnown.end() && mSeconds - known->second.open < kWindowSeconds;
	}

	void PluginEdits::Touch(DeviceID device) {
		if (IsInReach(device))
			mDocument.Touch();
	}

	bool PluginEdits::IsMoving(DeviceID device, ParamKey key) const {
		const auto moving = mMoving.find(device);
		return moving != mMoving.end() && moving->second.values.contains(key);
	}

	void PluginEdits::Commit() {
		if (!std::exchange(mUncommitted, false))
			return;
		StoreRemembered();
		mDocument.Drag(this, mLabel, [&](Draft& draft) {
			for (const auto& [device, entry] : mMoving)
				Store(draft, device, entry, true);
			for (const ParamRef& param : mTaught)
				edits::AddPanelControl(draft, {param.owner.value}, param.key);
		});
	}

	void PluginEdits::EndGesture() {
		Commit();
		if (mDocument.GetDragOwner() == this)
			mDocument.EndDrag();
		mMoving.clear();
		mTaught.clear();
	}

	std::optional<f64> PluginEdits::GetTold(DeviceID device, const Knob& knob) const {
		return knob.instance->AppliesEdits() ? mEngine.GetApplied(device, knob.index) : mHost.GetShown(device, knob.index);
	}

	bool PluginEdits::HasMoved(const Knob& knob, f64 told, Reason reason) {
		const f64 now = knob.instance->GetValue(knob.index);
		if (IsSame(now, told) || IsSame(now, knob.instance->GetAnswer(knob.index))) {
			*knob.known = {now};
			return false;
		}
		return reason != Reason::Looked || IsSame(std::exchange(knob.known->candidate, now), now);
	}

	void PluginEdits::Adopt(DeviceID id, Reason reason) {
		const Device* device = FindDevice(id);
		if (!device)
			return;
		DeviceValues changed = {device->GetPlugin()->state, {}};
		for (const PluginParamValue& stored : device->GetPlugin()->values) {
			const Knob knob = FindKnob(id, stored.key);
			if (!knob || IsMoving(id, stored.key) || mEngine.GetDriver({id, stored.key, {}}) != ParamDriver::None)
				continue;
			const std::optional<f64> told = GetTold(id, knob);
			if (told && IsSame(*told, stored.value) && HasMoved(knob, stored.value, reason))
				changed.values[stored.key] = knob.instance->GetValue(knob.index);
		}
		if (changed.values.empty())
			return;
		mDocument.Rewrite([&](Draft& draft) { Store(draft, id, changed, true); });
		Touch(id);
	}

	void PluginEdits::Insist(DeviceID device, Reason reason) {
		if (!mKnown.contains(device))
			return;
		mEngine.GetRuntime().VisitDriven([&](const ParamRef& param, f64) {
			const Knob knob = param.owner == OwnerID(device) ? FindKnob(device, param.key) : Knob();
			const std::optional<f64> told = knob ? GetTold(device, knob) : std::nullopt;
			if (!told || !std::isfinite(*told) || !HasMoved(knob, *told, reason))
				return;
			*knob.known = {knob.instance->GetValue(knob.index)};
			mEngine.SetApplied(device, knob.index, std::numeric_limits<f64>::quiet_NaN());
			mHost.Forget(device, knob.index);
		});
	}

	void PluginEdits::Sync() {
		EndGesture();
		for (const auto& [device, known] : mKnown)
			Adopt(device, Reason::Saving);
	}

	void PluginEdits::Look() {
		std::erase_if(mKnown, [&](const auto& entry) { return !mHost.Find(entry.first); });
		if (mKnown.empty())
			return;
		mTurn = (mTurn + 1) % mKnown.size();
		auto& [id, known] = *std::next(mKnown.begin(), (std::ptrdiff_t)mTurn);
		Adopt(id, Reason::Looked);
		Insist(id, Reason::Looked);
		const Device* device = FindDevice(id);
		// waiting edits need the values from before
		if (!device || std::ranges::find(mWaiting, id, &PluginHost::Event::device) != mWaiting.end())
			return;
		const PluginInstance& instance = *mHost.Find(id);
		for (u32 i = 0; i < std::min(kLooks, instance.GetParamCount()); ++i) {
			known.cursor = (known.cursor + 1) % instance.GetParamCount();
			if (const ParamKey key = instance.GetParams()[known.cursor].key; !IsStored(*device, key))
				known.values[key].value = instance.GetValue(known.cursor);
		}
	}
}
