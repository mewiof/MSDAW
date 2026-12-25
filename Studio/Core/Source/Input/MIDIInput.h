#pragma once

#include "Base/Queue.h"
#include "Devices/MIDIEvent.h"
#include "Input/MIDIPort.h"

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace daw {
	struct LiveEvent {
		MIDIEvent event;
		f64 seconds = 0.0;
	};

	class PortList {
	public:
		// null = can't open it now
		using Open = std::function<std::shared_ptr<void>(const MIDIPort::Device& device)>;

		void Follow(const std::vector<MIDIPort::Device>& devices, const Open& open);
		std::vector<std::string> GetOpen() const;
	private:
		// name + number (several devices can have the same name)
		std::map<std::pair<std::string, u32>, std::shared_ptr<void>> mPorts;
	};

	// looks for devices on a thread (drivers can block)
	class MIDIInput {
	public:
		// onEvent runs on a driver thread
		explicit MIDIInput(std::function<void(const MIDIEvent&)> onEvent) : mOnEvent(std::move(onEvent)) {}
		~MIDIInput();
		MIDIInput(const MIDIInput&) = delete;
		MIDIInput& operator=(const MIDIInput&) = delete;

		static std::vector<std::string> GetDevices();
		// 1st call opens the ports
		void SetIgnored(std::vector<std::string> names);
		std::vector<std::string> GetOpen() const;
		std::vector<LiveEvent> Take() { return mEvents.Take(); }
	private:
		void Run();
		void Receive(u32 message);

		std::function<void(const MIDIEvent&)> mOnEvent;
		Mailbox<LiveEvent> mEvents;

		mutable std::mutex mMutex;
		std::condition_variable mWake;
		std::vector<std::string> mIgnored;
		std::vector<std::string> mOpen;
		bool mStopping = false;
		std::thread mThread;
	};
}
