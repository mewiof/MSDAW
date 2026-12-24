#include "Input/MIDIPort.h"

#include "Base/Platform/Windows/WindowsText.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmeapi.h>

namespace daw {
	struct MIDIPort::State {
		std::function<void(u32 message)> onMessage;
		HMIDIIN handle = nullptr;

		static void CALLBACK OnMessage(HMIDIIN, UINT kind, DWORD_PTR user, DWORD_PTR message, DWORD_PTR) {
			if (kind == MIM_DATA)
				((State*)user)->onMessage((u32)message);
		}
	};

	std::vector<MIDIPort::Device> MIDIPort::GetDevices() {
		std::vector<Device> devices;
		for (u32 i = 0; i < midiInGetNumDevs(); ++i) {
			MIDIINCAPSW caps = {};
			const bool known = midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR;
			devices.push_back({known ? ToUTF8(std::wstring_view(caps.szPname)) : std::string(), i});
		}
		return devices;
	}

	MIDIPort::MIDIPort(const Device& device, std::function<void(u32 message)> onMessage) : mName(device.name), mState(new State{std::move(onMessage)}) {
		if (midiInOpen(&mState->handle, device.id, (DWORD_PTR)&State::OnMessage, (DWORD_PTR)mState.get(), CALLBACK_FUNCTION) == MMSYSERR_NOERROR)
			midiInStart(mState->handle);
		else
			mState->handle = nullptr;
	}

	MIDIPort::~MIDIPort() {
		if (!mState->handle)
			return;
		midiInReset(mState->handle);
		midiInClose(mState->handle);
	}

	bool MIDIPort::IsOpen() const {
		return mState->handle != nullptr;
	}
}
