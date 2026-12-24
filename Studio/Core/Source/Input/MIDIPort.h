#pragma once

#include "Base/Types.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace daw {
	class MIDIPort {
	public:
		struct Device {
			std::string name;
			u32 id = 0;
		};
		static std::vector<Device> GetDevices();

		// onMessage runs on another thread, status in the lowest byte
		MIDIPort(const Device& device, std::function<void(u32 message)> onMessage);
		~MIDIPort();
		MIDIPort(const MIDIPort&) = delete;
		MIDIPort& operator=(const MIDIPort&) = delete;

		const std::string& GetName() const { return mName; }
		bool IsOpen() const;
	private:
		struct State;
		std::string mName;
		std::unique_ptr<State> mState;
	};
}
