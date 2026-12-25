#include "Input/MIDIInput.h"

#include "Base/Log.h"

#include <algorithm>
#include <chrono>

namespace daw {
	namespace {
		constexpr std::chrono::seconds kPause(1);
	}

	void PortList::Follow(const std::vector<MIDIPort::Device>& devices, const Open& open) {
		std::map<std::string, u32> before;
		for (const auto& [key, port] : mPorts)
			++before[key.first];
		std::map<std::string, u32> now;
		for (const MIDIPort::Device& device : devices)
			++now[device.name];
		// no way to tell which one left (ids move)
		std::erase_if(mPorts, [&](const auto& entry) { return before[entry.first.first] != now[entry.first.first]; });

		std::map<std::string, u32> numbers;
		for (const MIDIPort::Device& device : devices) {
			const auto [entry, isNew] = mPorts.try_emplace({device.name, numbers[device.name]++});
			if (!entry->second)
				entry->second = open(device);
			if (isNew && !entry->second)
				LogWarning("couldn't open {} (another app may use it)", device.name);
		}
	}

	std::vector<std::string> PortList::GetOpen() const {
		std::vector<std::string> names;
		for (const auto& [key, port] : mPorts) {
			if (port)
				names.push_back(key.first);
		}
		return names;
	}

	MIDIInput::~MIDIInput() {
		{
			const std::lock_guard lock(mMutex);
			mStopping = true;
		}
		mWake.notify_one();
		if (mThread.joinable())
			mThread.join();
	}

	std::vector<std::string> MIDIInput::GetDevices() {
		std::vector<std::string> names;
		for (const MIDIPort::Device& device : MIDIPort::GetDevices())
			names.push_back(device.name);
		return names;
	}

	std::vector<std::string> MIDIInput::GetOpen() const {
		const std::lock_guard lock(mMutex);
		return mOpen;
	}

	void MIDIInput::SetIgnored(std::vector<std::string> names) {
		{
			const std::lock_guard lock(mMutex);
			mIgnored = std::move(names);
		}
		mWake.notify_one();
		if (!mThread.joinable())
			mThread = std::thread([this] { Run(); });
	}

	void MIDIInput::Run() {
		PortList ports;
		std::unique_lock lock(mMutex);
		while (!mStopping) {
			const std::vector<std::string> ignored = mIgnored;
			lock.unlock();
			std::vector<MIDIPort::Device> devices = MIDIPort::GetDevices();
			std::erase_if(devices, [&](const MIDIPort::Device& device) { return device.name.empty() || std::ranges::find(ignored, device.name) != ignored.end(); });
			ports.Follow(devices, [this](const MIDIPort::Device& device) {
				auto port = std::make_shared<MIDIPort>(device, [this](u32 message) { Receive(message); });
				return port->IsOpen() ? port : nullptr;
			});
			lock.lock();
			mOpen = ports.GetOpen();
			mWake.wait_for(lock, kPause, [&] { return mStopping || mIgnored != ignored; });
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
