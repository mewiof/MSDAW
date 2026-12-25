#pragma once

#include "Input/LiveKeys.h"
#include "Input/MIDIInput.h"
#include "Session/Preferences.h"
#include "Session/Session.h"

#include <bitset>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace daw {
	class LiveInput {
	public:
		LiveInput(Session& session, const Preferences& preferences);

		// time of the frame (recorded notes start there)
		void SetTime(f64 seconds) { mSeconds = seconds; }
		void Update(TrackID track);

		bool PressKey(std::string_view key);
		void ReleaseKey(std::string_view key);
		void ReleaseKeys();

		void PressNote(u8 pitch, u8 velocity);
		void ReleaseNote(u8 pitch);

		const LiveKeys& GetKeys() const { return mKeys; }
		const std::bitset<128>& GetHeld() const { return mHeld; }
	private:
		Session& mSession;
		const Preferences& mPreferences;
		MIDIInput mHardware;
		LiveKeys mKeys;
		std::bitset<128> mHeld;
		TrackID mTrack;
		f64 mSeconds = 0.0;
		std::optional<std::vector<std::string>> mIgnored;
		std::vector<std::string> mOpen;
	};
}
