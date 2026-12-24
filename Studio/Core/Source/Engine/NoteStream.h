#pragma once

#include "Base/Types.h"
#include "Devices/MIDIEvent.h"

#include <array>
#include <bitset>

namespace daw {
	class NoteStream {
	public:
		static constexpr u32 kCapacity = 4096;

		void Add(u64 clock, const MIDIEvent& event);
		void Forget() { mBegin = mEnd; }

		u64 Find(u64 clock) const;
		u64 GetEnd() const { return mEnd; }

		bool Read(u64& next, u64 clock, u32 frames, u32 delay, MIDIList& out) const;
	private:
		struct Entry {
			u64 clock = 0;
			MIDIEvent event;
		};

		std::array<Entry, kCapacity> mEntries;
		u64 mBegin = 0;
		u64 mEnd = 0;
	};

	struct NoteOutput {
		NoteStream stream;
		MIDIList part;
		std::bitset<128> held;

		void Flush(u64 clock);
		void Release(u64 clock);
	};
}
