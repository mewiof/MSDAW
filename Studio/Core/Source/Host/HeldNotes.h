#pragma once

#include "Base/Types.h"
#include "Devices/MIDIEvent.h"

#include <array>

namespace daw {
	class HeldNotes {
	public:
		void Follow(const MIDIEvent& event) {
			if (event.IsNoteOn() && mCount < mNotes.size())
				mNotes[mCount++] = event;
			if (!event.IsNoteOff())
				return;
			for (u32 i = 0; i < mCount; ++i) {
				if (mNotes[i].data1 == event.data1 && GetChannel(mNotes[i]) == GetChannel(event) && mNotes[i].note == event.note) {
					mNotes[i] = mNotes[--mCount];
					return;
				}
			}
		}

		template <typename Visit>
		void Release(Visit&& visit) {
			for (u32 i = 0; i < mCount; ++i) {
				MIDIEvent end = MIDIEvent::NoteOff(0, mNotes[i].data1, mNotes[i].note);
				end.status |= GetChannel(mNotes[i]);
				visit(end);
			}
			mCount = 0;
		}

		static constexpr u32 kCapacity = 512;
	private:
		static u8 GetChannel(const MIDIEvent& event) { return event.status & 0x0F; }

		std::array<MIDIEvent, kCapacity> mNotes;
		u32 mCount = 0;
	};
}
