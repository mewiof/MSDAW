#pragma once

#include "Input/LiveKeys.h"
#include "Input/MIDIInput.h"
#include "Session/Preferences.h"
#include "Session/Session.h"

#include <bitset>
#include <string_view>

namespace daw {
	class LiveInput {
	public:
		LiveInput(Session& session, const Preferences& preferences);

		void Update(TrackID track, f64 seconds);

		bool PressKey(std::string_view key);
		void ReleaseKey(std::string_view key);
		void ReleaseKeys();

		void PressNote(u8 pitch, u8 velocity);
		void ReleaseNote(u8 pitch);

		const LiveKeys& GetKeys() const { return mKeys; }
		const std::bitset<128>& GetHeld() const { return mHeld; }
	private:
		void Send(const MIDIEvent& event);

		Session& mSession;
		const Preferences& mPreferences;
		MIDIInput mHardware;
		LiveKeys mKeys;
		std::bitset<128> mHeld;
		TrackID mTrack;
		f64 mSeconds = 0.0;
		f64 mLooked = -1.0;
	};
}
