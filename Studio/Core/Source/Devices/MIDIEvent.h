#pragma once

#include "Base/Types.h"

#include <algorithm>
#include <array>
#include <span>

namespace daw {
	struct MIDIEvent {
		u32 frame = 0;
		u8 status = 0;
		u8 data1 = 0;
		u8 data2 = 0;
		i32 note = -1;

		u8 GetKind() const { return status & 0xF0; }
		bool IsNoteOn() const { return GetKind() == 0x90 && data2 > 0; }
		bool IsNoteOff() const { return GetKind() == 0x80 || (GetKind() == 0x90 && data2 == 0); }

		static MIDIEvent NoteOn(u32 frame, u8 pitch, u8 velocity, i32 note) { return {frame, 0x90, pitch, velocity, note}; }
		static MIDIEvent NoteOff(u32 frame, u8 pitch, i32 note) { return {frame, 0x80, pitch, 0, note}; }
	};

	class MIDIList {
	public:
		static constexpr u32 kCapacity = 2048;

		bool Add(const MIDIEvent& event) {
			if (mCount == kCapacity)
				return false;
			mEvents[mCount++] = event;
			return true;
		}

		void Sort() {
			const auto rank = [](const MIDIEvent& event) { return (u64)event.frame * 2 + (event.IsNoteOn() ? 1 : 0); };
			for (u32 i = 1; i < mCount; ++i) {
				const MIDIEvent event = mEvents[i];
				u32 at = i;
				for (; at > 0 && rank(mEvents[at - 1]) > rank(event); --at)
					mEvents[at] = mEvents[at - 1];
				mEvents[at] = event;
			}
		}

		void Clear() { mCount = 0; }
		u32 GetCount() const { return mCount; }
		u32 GetSpace() const { return kCapacity - mCount; }
		std::span<const MIDIEvent> Get() const { return {mEvents.data(), mCount}; }
		std::span<MIDIEvent> Edit() { return {mEvents.data(), mCount}; }

		MIDIList() = default;
		MIDIList(const MIDIList&) = delete;
		MIDIList& operator=(const MIDIList&) = delete;
	private:
		std::array<MIDIEvent, kCapacity> mEvents;
		u32 mCount = 0;
	};
}
