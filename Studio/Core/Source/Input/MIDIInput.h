#pragma once

#include "Base/Queue.h"
#include "Devices/MIDIEvent.h"
#include "Input/MIDIPort.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace daw {
	struct LiveEvent {
		MIDIEvent event;
		f64 seconds = 0.0;
	};

	class MIDIInput {
	public:
		// onEvent runs on a driver thread
		explicit MIDIInput(std::function<void(const MIDIEvent&)> onEvent);
		MIDIInput(const MIDIInput&) = delete;
		MIDIInput& operator=(const MIDIInput&) = delete;

		static std::vector<std::string> GetDevices();
		void SetIgnored(std::vector<std::string> names);
		void Refresh();
		std::vector<std::string> GetOpen() const;
		std::vector<LiveEvent> Take() { return mEvents.Take(); }
	private:
		void Receive(u32 message);

		std::function<void(const MIDIEvent&)> mOnEvent;
		std::vector<std::string> mIgnored;
		Mailbox<LiveEvent> mEvents;
		// last member (ports call back until destroyed)
		std::vector<std::unique_ptr<MIDIPort>> mPorts;
	};
}
