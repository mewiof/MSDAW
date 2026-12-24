#include "App/LiveInput.h"

#include <algorithm>

namespace daw {
	LiveInput::LiveInput(Session& session, const Preferences& preferences) : mSession(session), mPreferences(preferences), mHardware([&session](const MIDIEvent& event) { session.GetEngine().PlayInput(event); }) {}

	void LiveInput::Update(TrackID track, f64 seconds) {
		mSeconds = seconds;
		mTrack = track;
		mSession.GetEngine().SetInputTrack(track);
		if (seconds - mLooked > 1.0) {
			mLooked = seconds;
			const std::vector<std::string> before = mHardware.GetOpen();
			mHardware.SetIgnored(mPreferences.ignoredInputs);
			mHardware.Refresh();
			const std::vector<std::string> open = mHardware.GetOpen();
			if (std::ranges::any_of(before, [&](const std::string& name) { return std::ranges::find(open, name) == open.end(); })) {
				mSession.GetEngine().ReleaseNotes();
				mHeld.reset();
			}
		}
		for (const LiveEvent& event : mHardware.Take()) {
			if (event.event.IsNoteOn())
				mHeld.set(event.event.data1 & 127);
			else if (event.event.IsNoteOff())
				mHeld.reset(event.event.data1 & 127);
			mSession.Record(event);
		}
		if (!mPreferences.computerKeyboard)
			ReleaseKeys();
	}

	bool LiveInput::PressKey(std::string_view key) {
		if (!mPreferences.computerKeyboard || key.size() != 1)
			return false;
		switch (key.front()) {
		case 'Z':
			mKeys.ShiftOctave(-1);
			return true;
		case 'X':
			mKeys.ShiftOctave(1);
			return true;
		case 'C':
			mKeys.ShiftVelocity(-1);
			return true;
		case 'V':
			mKeys.ShiftVelocity(1);
			return true;
		default:
			break;
		}
		if (!LiveKeys::GetPlace(key.front()))
			return false;
		if (const std::optional<u8> pitch = mKeys.Press(key.front()))
			PressNote(*pitch, mKeys.GetVelocity());
		return true;
	}

	void LiveInput::ReleaseKey(std::string_view key) {
		if (key.size() != 1)
			return;
		if (const std::optional<u8> pitch = mKeys.Release(key.front()))
			ReleaseNote(*pitch);
	}

	void LiveInput::ReleaseKeys() {
		for (const u8 pitch : mKeys.ReleaseAll())
			ReleaseNote(pitch);
	}

	void LiveInput::PressNote(u8 pitch, u8 velocity) {
		if (mTrack)
			mSession.GetEngine().NoteOn(mTrack, pitch, velocity);
		mHeld.set(pitch & 127);
		mSession.Record({MIDIEvent::NoteOn(0, pitch, velocity, -1), mSeconds});
	}

	void LiveInput::ReleaseNote(u8 pitch) {
		mSession.GetEngine().NoteOff(pitch);
		mHeld.reset(pitch & 127);
		mSession.Record({MIDIEvent::NoteOff(0, pitch, -1), mSeconds});
	}
}
