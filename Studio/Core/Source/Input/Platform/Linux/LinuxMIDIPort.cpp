#include "Input/Platform/Linux/LinuxMIDIPort.h"

#include "Input/MIDIPort.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <format>
#include <mutex>
#include <thread>

namespace daw {
	namespace {
		int OpenSequencer() {
			return open("/dev/snd/seq", O_RDWR | O_NONBLOCK | O_CLOEXEC);
		}

		template <usize Size>
		std::string GetText(const char (&text)[Size]) {
			return {text, strnlen(text, Size)};
		}
	}

	struct MIDIPort::State {
		std::function<void(u32 message)> onMessage;
		int sequencer = -1;
		int stop = -1;
		std::thread thread = {};

		bool Connect(const Device& device);
		void Run();
	};

	std::vector<MIDIPort::Device> MIDIPort::GetDevices() {
		static std::mutex sMutex;
		const std::lock_guard lock(sMutex);
		// never closed (other apps get notified of new clients)
		static int sSequencer = -1;
		if (sSequencer < 0)
			sSequencer = OpenSequencer();
		std::vector<Device> devices;
		snd_seq_client_info client = {};
		client.client = SNDRV_SEQ_CLIENT_SYSTEM;
		while (sSequencer >= 0 && ioctl(sSequencer, SNDRV_SEQ_IOCTL_QUERY_NEXT_CLIENT, &client) == 0) {
			const std::string owner = GetText(client.name);
			if (owner == "Midi Through")
				continue;
			snd_seq_port_info port = {};
			port.addr.client = (unsigned char)client.client;
			port.addr.port = 255;
			while (ioctl(sSequencer, SNDRV_SEQ_IOCTL_QUERY_NEXT_PORT, &port) == 0) {
				constexpr unsigned kNeeded = SNDRV_SEQ_PORT_CAP_READ | SNDRV_SEQ_PORT_CAP_SUBS_READ;
				if ((port.capability & (kNeeded | SNDRV_SEQ_PORT_CAP_NO_EXPORT)) != kNeeded)
					continue;
				const std::string name = GetText(port.name);
				devices.push_back({name.starts_with(owner) ? name : std::format("{} {}", owner, name), (u32)port.addr.client << 8 | port.addr.port});
			}
		}
		return devices;
	}

	bool MIDIPort::State::Connect(const Device& device) {
		sequencer = OpenSequencer();
		stop = eventfd(0, EFD_CLOEXEC);
		int number = 0;
		if (sequencer < 0 || stop < 0 || ioctl(sequencer, SNDRV_SEQ_IOCTL_CLIENT_ID, &number) != 0)
			return false;
		snd_seq_client_info client = {};
		client.client = number;
		client.type = USER_CLIENT;
		std::strcpy(client.name, "MSDAW");
		snd_seq_port_info port = {};
		port.addr.client = (unsigned char)number;
		std::strcpy(port.name, "Input");
		port.capability = SNDRV_SEQ_PORT_CAP_WRITE | SNDRV_SEQ_PORT_CAP_SUBS_WRITE;
		port.type = SNDRV_SEQ_PORT_TYPE_MIDI_GENERIC | SNDRV_SEQ_PORT_TYPE_APPLICATION;
		port.midi_channels = 16;
		if (ioctl(sequencer, SNDRV_SEQ_IOCTL_SET_CLIENT_INFO, &client) != 0 || ioctl(sequencer, SNDRV_SEQ_IOCTL_CREATE_PORT, &port) != 0)
			return false;
		snd_seq_port_subscribe wires = {};
		wires.sender = {(unsigned char)(device.id >> 8), (unsigned char)device.id};
		wires.dest = port.addr;
		return ioctl(sequencer, SNDRV_SEQ_IOCTL_SUBSCRIBE_PORT, &wires) == 0;
	}

	void MIDIPort::State::Run() {
		std::array<snd_seq_event, 128> events;
		for (;;) {
			pollfd waits[] = {{sequencer, POLLIN, 0}, {stop, POLLIN, 0}};
			if (poll(waits, 2, -1) < 0 && errno != EINTR)
				return;
			if (waits[1].revents != 0)
				return;
			const ssize_t size = read(sequencer, events.data(), sizeof(events));
			// ENOSPC = lost events (not fatal)
			if (size < 0 && errno != EAGAIN && errno != EINTR && errno != ENOSPC)
				return;
			const usize count = (usize)std::max<ssize_t>(size, 0) / sizeof(snd_seq_event);
			for (usize i = 0; i < count; ++i) {
				if (const std::optional<u32> message = ReadSequencerEvent(events[i]))
					onMessage(*message);
				if ((events[i].flags & SNDRV_SEQ_EVENT_LENGTH_MASK) == SNDRV_SEQ_EVENT_LENGTH_VARIABLE)
					i += (events[i].data.ext.len + sizeof(snd_seq_event) - 1) / sizeof(snd_seq_event);
			}
		}
	}

	std::optional<u32> ReadSequencerEvent(const snd_seq_event& event) {
		const auto make = [](u32 kind, u32 channel, i32 first, i32 second) { return kind | (channel & 15) | (u32)std::clamp(first, 0, 127) << 8 | (u32)std::clamp(second, 0, 127) << 16; };
		const auto& note = event.data.note;
		const auto& control = event.data.control;
		switch (event.type) {
		case SNDRV_SEQ_EVENT_NOTEON:
			return make(0x90, note.channel, note.note, note.velocity);
		case SNDRV_SEQ_EVENT_NOTEOFF:
			return make(0x80, note.channel, note.note, note.velocity);
		case SNDRV_SEQ_EVENT_KEYPRESS:
			return make(0xA0, note.channel, note.note, note.velocity);
		case SNDRV_SEQ_EVENT_CONTROLLER:
			return make(0xB0, control.channel, (i32)control.param, control.value);
		case SNDRV_SEQ_EVENT_PGMCHANGE:
			return make(0xC0, control.channel, control.value, 0);
		case SNDRV_SEQ_EVENT_CHANPRESS:
			return make(0xD0, control.channel, control.value, 0);
		case SNDRV_SEQ_EVENT_PITCHBEND: {
			const i32 value = std::clamp(control.value + 8192, 0, 16383);
			return make(0xE0, control.channel, value & 127, value >> 7);
		}
		default:
			return std::nullopt;
		}
	}

	MIDIPort::MIDIPort(const Device& device, std::function<void(u32 message)> onMessage) : mName(device.name), mState(new State{std::move(onMessage)}) {
		if (mState->Connect(device))
			mState->thread = std::thread([this] { mState->Run(); });
	}

	MIDIPort::~MIDIPort() {
		if (mState->thread.joinable()) {
			eventfd_write(mState->stop, 1);
			mState->thread.join();
		}
		for (const int file : {mState->sequencer, mState->stop}) {
			if (file >= 0)
				close(file);
		}
	}

	bool MIDIPort::IsOpen() const {
		return mState->thread.joinable();
	}
}
