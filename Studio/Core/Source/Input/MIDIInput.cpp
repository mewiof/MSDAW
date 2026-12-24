#include "Input/MIDIInput.h"

#include "Base/Log.h"

#include <algorithm>
#include <chrono>

namespace daw {
	MIDIInput::MIDIInput(std::function<void(const MIDIEvent&)> onEvent) : mOnEvent(std::move(onEvent)) {}

	std::vector<std::string> MIDIInput::GetDevices() {
		std::vector<std::string> names;
		for (const MIDIPort::Device& device : MIDIPort::GetDevices())
			names.push_back(device.name);
		return names;
	}

	std::vector<std::string> MIDIInput::GetOpen() const {
		std::vector<std::string> names;
		for (const std::unique_ptr<MIDIPort>& port : mPorts) {
			if (port->IsOpen())
				names.push_back(port->GetName());
		}
		return names;
	}

	void MIDIInput::SetIgnored(std::vector<std::string> names) {
		mIgnored = std::move(names);
		Refresh();
	}

	void MIDIInput::Refresh() {
		std::vector<MIDIPort::Device> devices = MIDIPort::GetDevices();
		std::erase_if(devices, [&](const MIDIPort::Device& device) { return device.name.empty() || std::ranges::find(mIgnored, device.name) != mIgnored.end(); });
		std::erase_if(mPorts, [&](const std::unique_ptr<MIDIPort>& port) { return std::ranges::find(devices, port->GetName(), &MIDIPort::Device::name) == devices.end(); });
		for (const MIDIPort::Device& device : devices) {
			if (std::ranges::find(mPorts, device.name, [](const std::unique_ptr<MIDIPort>& port) { return port->GetName(); }) != mPorts.end())
				continue;
			mPorts.push_back(std::make_unique<MIDIPort>(device, [this](u32 message) { Receive(message); }));
			if (!mPorts.back()->IsOpen())
				LogWarning("couldn't open {} (another app may use it)", device.name);
		}
	}

	void MIDIInput::Receive(u32 message) {
		const MIDIEvent event = {0, (u8)message, (u8)(message >> 8), (u8)(message >> 16), -1};
		if (event.status >= 0xF0 || event.status < 0x80)
			return;
		mOnEvent(event);
		mEvents.Post({event, std::chrono::duration<f64>(std::chrono::steady_clock::now().time_since_epoch()).count()});
	}
}
