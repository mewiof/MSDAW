#include "Host/PluginHost.h"

#include "Base/Log.h"
#include "Base/Text.h"
#include "Host/PluginFile.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>

namespace daw {
	namespace {
		constexpr f64 kParkSeconds = 120.0;
		constexpr usize kMaxParked = 8;
		constexpr f64 kIdleSeconds = 1.0 / 32.0;
		constexpr f64 kRestSeconds = 0.5;

		void ForEachPlugin(const Project& project, const std::function<void(const Device& device, const Plugin& plugin)>& visit) {
			const auto visitTrack = [&](const Track& track) {
				find::ForEachDevice(track.devices, [&](const Device& device) {
					if (const Plugin* plugin = device.GetPlugin())
						visit(device, *plugin);
				});
			};
			find::ForEachTrack(project.tracks, [&](const Track& track, u32) { visitTrack(track); });
			visitTrack(*project.master);
		}
	}

	PluginHost::~PluginHost() {
		CloseEditors();
	}

	void PluginHost::Follow(const Project& project) {
		for (auto& [id, slot] : mSlots)
			slot.present = false;
		mQueue.clear();
		ForEachPlugin(project, [&](const Device& device, const Plugin& plugin) {
			Slot& slot = mSlots[device.id];
			slot.present = true;
			const bool replaced = slot.instance && slot.cell != plugin.state;
			if (replaced)
				Capture(slot);
			else if (!slot.instance && slot.ref != plugin.ref)
				Wait(slot);
			slot.cell = plugin.state;
			slot.ref = plugin.ref;
			slot.listens = (bool)plugin.sidechain.source;
			if (replaced)
				Restore(slot);
			if (slot.instance)
				slot.instance->UseSidechain(slot.listens);
			if (replaced || (slot.instance && slot.left > 0.0))
				mEvents.push_back({device.id, {PluginEvent::Kind::Params}});
			if (slot.state == State::Waiting)
				mQueue.push_back(device.id);
		});
		for (auto& [id, slot] : mSlots) {
			if (!slot.present)
				Park(slot);
		}
	}

	void PluginHost::Capture(const Slot& slot) {
		if (!slot.instance || slot.refused)
			return;
		PluginState state = slot.instance->SaveState();
		if (!state.data.empty() || !state.controller.empty())
			slot.cell->latest = std::make_shared<const PluginState>(std::move(state));
	}

	void PluginHost::Restore(Slot& slot) {
		const Status status = slot.cell->latest ? slot.instance->LoadState(*slot.cell->latest) : Status();
		slot.refused = !status;
		slot.error = status.message;
		slot.shown.assign(slot.instance->GetParamCount(), std::numeric_limits<f64>::quiet_NaN());
	}

	void PluginHost::Park(Slot& slot) {
		if (slot.left > 0.0)
			return;
		slot.left = std::max(mSeconds, std::numeric_limits<f64>::min());
		if (slot.instance)
			slot.instance->CloseEditor();
		Capture(slot);
	}

	void PluginHost::DropParked() {
		std::vector<std::pair<f64, DeviceID>> parked;
		for (auto& [id, slot] : mSlots) {
			if (slot.present)
				slot.left = 0.0;
			else
				parked.push_back({slot.left, id});
		}
		std::sort(parked.begin(), parked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		for (usize i = 0; i < parked.size(); ++i) {
			const auto& [left, id] = parked[i];
			if (mSeconds - left > kParkSeconds || parked.size() - i > kMaxParked || !mSlots[id].instance)
				mSlots.erase(id);
		}
	}

	bool PluginHost::Update(const Ref<Project>& project, f64 seconds) {
		mSeconds = seconds;
		EditorWindow::Update();
		if (project != mProject) {
			mProject = project;
			Follow(*project);
		}
		DropParked();

		// a load blocks, cards should show it 1 frame before
		bool changed = false;
		const auto next = std::ranges::find_if(mQueue, [&](DeviceID id) { return mSlots[id].announced; });
		if (next != mQueue.end()) {
			const DeviceID id = *next;
			mQueue.erase(next);
			Slot& slot = mSlots[id];
			Load(id, slot);
			changed = slot.state == State::Running;
		}
		for (const DeviceID id : mQueue)
			mSlots[id].announced = true;
		const bool idle = seconds - mIdled >= kIdleSeconds || seconds < mIdled;
		if (idle)
			mIdled = seconds;
		for (auto& [id, slot] : mSlots) {
			if (slot.instance && slot.present)
				changed |= UpdateSlot(id, slot, idle);
		}
		return changed;
	}

	void PluginHost::LoadAll(const Ref<Project>& project) {
		mProject = project;
		Follow(*project);
		for (const DeviceID id : std::exchange(mQueue, {}))
			Load(id, mSlots[id]);
	}

	bool PluginHost::IsLoading() const {
		return !mQueue.empty();
	}

	bool PluginHost::UpdateSlot(DeviceID device, Slot& slot, bool idle) {
		slot.instance->Update();
		if (idle)
			slot.instance->IdleEditor();
		bool changed = false;
		for (const PluginEvent& event : slot.instance->TakeEvents()) {
			mEvents.push_back({device, event});
			if (event.kind == PluginEvent::Kind::Params)
				slot.shown.assign(slot.instance->GetParamCount(), std::numeric_limits<f64>::quiet_NaN());
			changed |= event.kind == PluginEvent::Kind::Params || event.kind == PluginEvent::Kind::Latency;
			if (!slot.instance->IsEditorOpen())
				continue;
			const u32 index = slot.instance->FindParam(event.key);
			if (event.kind == PluginEvent::Kind::Edit && index < slot.shown.size())
				slot.shown[index] = event.value;
			if (event.kind == PluginEvent::Kind::Edit || event.kind == PluginEvent::Kind::Values || event.kind == PluginEvent::Kind::Touched)
				slot.refused = false;
		}

		if (const u32 blocks = slot.instance->GetBlockCount(); blocks != slot.blocks) {
			slot.blocks = blocks;
			slot.ran = mSeconds;
			slot.clean = false;
		} else if (!slot.clean && mSeconds - slot.ran > kRestSeconds && slot.ref.format == PluginFormat::VST2) {
			slot.instance->Clean();
			slot.clean = true;
		}
		return changed;
	}

	void PluginHost::Load(DeviceID device, Slot& slot) {
		PluginRef ref = slot.ref;
		std::error_code error;
		slot.error.clear();
		slot.state = State::Missing;
		if (ref.path.empty() || !std::filesystem::exists(ResolvePluginPath(TextPath(ref.path)), error)) {
			const std::optional<PluginRef> found = mHooks.locate ? mHooks.locate(ref) : std::nullopt;
			if (!found) {
				slot.error = "not installed";
				return;
			}
			ref = *found;
		}
		slot.path = ref.path;
		slot.state = State::Failed;
		if (const Status allowed = mHooks.before ? mHooks.before(ref) : Status(); !allowed) {
			slot.error = allowed.message;
			return;
		}
		Status status;
		slot.instance = OpenPlugin(ref, slot.cell->latest.get(), mSampleRate, mOffline, status);
		if (mHooks.after)
			mHooks.after();
		if (!status)
			LogWarning("{} ({}): {}", ref.name, ref.path, status.message);
		slot.error = status.message;
		if (!slot.instance)
			return;
		slot.state = State::Running;
		slot.refused = !status;
		slot.instance->UseSidechain(slot.listens);
		slot.shown.assign(slot.instance->GetParamCount(), std::numeric_limits<f64>::quiet_NaN());
		slot.blocks = 0;
		slot.clean = true;
		mEvents.push_back({device, {PluginEvent::Kind::Loaded}});
	}

	void PluginHost::Wait(Slot& slot) {
		slot.state = State::Waiting;
		slot.announced = false;
	}

	void PluginHost::Retry(DeviceID device) {
		const auto found = mSlots.find(device);
		if (found == mSlots.end() || found->second.instance || !found->second.present || found->second.state == State::Waiting)
			return;
		Wait(found->second);
		mQueue.push_back(device);
	}

	void PluginHost::RetryMissing() {
		for (const auto& [id, slot] : mSlots) {
			if (slot.state == State::Missing)
				Retry(id);
		}
	}

	std::shared_ptr<Processor> PluginHost::GetProcessor(const Device& device) const {
		const Slot* slot = FindSlot(device.id);
		return slot ? slot->instance : nullptr;
	}

	void PluginHost::Prepare(f64 sampleRate, bool offline) {
		mSampleRate = sampleRate;
		mOffline = offline;
		for (auto& [id, slot] : mSlots) {
			if (slot.instance)
				slot.instance->SetUp(sampleRate, offline);
		}
	}

	const PluginHost::Slot* PluginHost::FindSlot(DeviceID device) const {
		const auto found = mSlots.find(device);
		return found != mSlots.end() ? &found->second : nullptr;
	}

	PluginInstance* PluginHost::Find(DeviceID device) const {
		const Slot* slot = FindSlot(device);
		return slot && slot->present ? slot->instance.get() : nullptr;
	}

	PluginHost::State PluginHost::GetState(DeviceID device) const {
		const Slot* slot = FindSlot(device);
		return slot && slot->present ? slot->state : State::None;
	}

	const std::string& PluginHost::GetError(DeviceID device) const {
		static const std::string kNone;
		const Slot* slot = FindSlot(device);
		return slot ? slot->error : kNone;
	}

	const std::string& PluginHost::GetPath(DeviceID device) const {
		static const std::string kNone;
		const Slot* slot = FindSlot(device);
		return slot ? slot->path : kNone;
	}

	bool PluginHost::TakesNotes(const std::vector<Ref<Device>>& devices) const {
		bool takes = false;
		find::ForEachDevice(devices, [&](const Device& device) {
			const PluginInstance* instance = Find(device.id);
			takes |= instance && instance->HasNoteInput();
		});
		return takes;
	}

	void PluginHost::Show(DeviceID device, ParamKey key, f64 value) {
		const auto found = mSlots.find(device);
		if (found == mSlots.end() || !found->second.instance || found->second.instance->AppliesEdits())
			return;
		Slot& slot = found->second;
		const u32 index = slot.instance->FindParam(key);
		if (index >= slot.shown.size() || slot.shown[index] == value)
			return;
		slot.shown[index] = value;
		slot.instance->Show(index, value);
	}

	std::optional<f64> PluginHost::GetShown(DeviceID device, u32 index) const {
		const Slot* slot = FindSlot(device);
		return slot && slot->instance && index < slot->shown.size() ? std::optional(slot->shown[index]) : std::nullopt;
	}

	void PluginHost::Forget(DeviceID device, u32 index) {
		const auto found = mSlots.find(device);
		if (found != mSlots.end() && index < found->second.shown.size())
			found->second.shown[index] = std::numeric_limits<f64>::quiet_NaN();
	}

	void PluginHost::Silence() {
		for (auto& [id, slot] : mSlots) {
			if (slot.instance && !slot.clean)
				slot.instance->Clean();
			slot.clean = true;
		}
	}

	void PluginHost::Capture(const Project& project) {
		ForEachPlugin(project, [&](const Device& device, const Plugin&) { Capture(device); });
	}

	void PluginHost::Capture(const Device& device) {
		const Slot* slot = FindSlot(device.id);
		// a state replaced since the last update isn't loaded yet
		if (slot && device.GetPlugin() && slot->cell == device.GetPlugin()->state)
			Capture(*slot);
	}

	void PluginHost::Clear() {
		CloseEditors();
		mSlots.clear();
		mQueue.clear();
		mEvents.clear();
		mProject = nullptr;
	}

	void PluginHost::CloseEditors() {
		for (auto& [id, slot] : mSlots) {
			if (slot.instance)
				slot.instance->CloseEditor();
		}
	}
}
