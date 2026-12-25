#pragma once

#include "Host/PluginInstance.h"
#include "Model/Project.h"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace daw {
	class PluginHost {
	public:
		enum class State : u8 {
			None,
			Waiting,
			Running,
			Missing,
			Failed
		};

		struct Hooks {
			std::function<std::optional<PluginRef>(const PluginRef& ref)> locate;
			std::function<Status(const PluginRef& ref)> before;
			std::function<void()> after;
		};

		struct Event {
			DeviceID device;
			PluginEvent event;
		};

		explicit PluginHost(Hooks hooks = {}) : mHooks(std::move(hooks)) {}
		~PluginHost();
		PluginHost(const PluginHost&) = delete;
		PluginHost& operator=(const PluginHost&) = delete;

		bool Update(const Ref<Project>& project, f64 seconds);
		void LoadAll(const Ref<Project>& project);
		bool IsLoading() const;
		std::vector<Event> TakeEvents() { return std::exchange(mEvents, {}); }

		std::shared_ptr<Processor> GetProcessor(const Device& device) const;
		void Prepare(f64 sampleRate, bool offline);

		PluginInstance* Find(DeviceID device) const;
		State GetState(DeviceID device) const;
		const std::string& GetError(DeviceID device) const;
		// file of the last load, can differ from the device's
		const std::string& GetPath(DeviceID device) const;
		bool TakesNotes(const std::vector<Ref<Device>>& devices) const;
		void Retry(DeviceID device);
		void RetryMissing();

		void Show(DeviceID device, ParamKey key, f64 value);
		std::optional<f64> GetShown(DeviceID device, u32 index) const;
		void Forget(DeviceID device, u32 index);
		void Silence();

		void Capture(const Project& project);
		void Capture(const Device& device);
		void CloseEditors();
		void Clear();
	private:
		struct Slot {
			State state = State::Waiting;
			bool announced = false;
			std::string error;
			PluginRef ref;
			std::string path;
			std::shared_ptr<PluginStateCell> cell;
			std::shared_ptr<PluginInstance> instance;
			// couldn't read its state, a capture would replace it with defaults
			bool refused = false;
			bool listens = false;
			std::vector<f64> shown;
			bool present = false;
			f64 left = 0.0;
			u32 blocks = 0;
			f64 ran = 0.0;
			bool clean = true;
		};

		void Follow(const Project& project);
		static void Capture(const Slot& slot);
		static void Restore(Slot& slot);
		void Park(Slot& slot);
		void DropParked();
		static void Wait(Slot& slot);
		void Load(DeviceID device, Slot& slot);
		bool UpdateSlot(DeviceID device, Slot& slot, bool idle);
		const Slot* FindSlot(DeviceID device) const;

		Hooks mHooks;
		std::unordered_map<DeviceID, Slot> mSlots;
		std::vector<DeviceID> mQueue;
		std::vector<Event> mEvents;
		Ref<Project> mProject;
		f64 mSampleRate = 48000.0;
		bool mOffline = false;
		f64 mSeconds = 0.0;
		f64 mIdled = 0.0;
	};
}
