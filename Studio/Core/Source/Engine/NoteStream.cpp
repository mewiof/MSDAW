#include "Engine/NoteStream.h"

#include <algorithm>

namespace daw {
	void NoteStream::Add(u64 clock, const MIDIEvent& event) {
		mEntries[mEnd % kCapacity] = {clock, event};
		++mEnd;
		mBegin = std::max(mBegin, mEnd - std::min<u64>(mEnd, kCapacity));
	}

	u64 NoteStream::Find(u64 clock) const {
		u64 at = mEnd;
		while (at > mBegin && mEntries[(at - 1) % kCapacity].clock >= clock)
			--at;
		return at;
	}

	bool NoteStream::Read(u64& next, u64 clock, u32 frames, u32 delay, MIDIList& out) const {
		const bool whole = next >= mBegin;
		next = std::max(next, mBegin);
		for (; next < mEnd; ++next) {
			const Entry& entry = mEntries[next % kCapacity];
			const u64 due = entry.clock + delay;
			if (due >= clock + frames)
				break;
			MIDIEvent event = entry.event;
			event.frame = due > clock ? (u32)(due - clock) : 0;
			if (due <= clock && event.IsNoteOff()) {
				for (const MIDIEvent& start : out.Get()) {
					if (start.IsNoteOn() && start.note == event.note && start.data1 == event.data1)
						event.frame = std::max(event.frame, start.frame + 1);
				}
			}
			if (!out.Add(event))
				break;
		}
		out.Sort();
		return whole;
	}

	void NoteOutput::Flush(u64 clock) {
		part.Sort();
		for (const MIDIEvent& event : part.Get()) {
			if (event.IsNoteOn())
				held.set(event.data1 & 127);
			if (event.IsNoteOff())
				held.reset(event.data1 & 127);
			stream.Add(clock + event.frame, event);
		}
		part.Clear();
	}

	void NoteOutput::Release(u64 clock) {
		for (u32 pitch = 0; pitch < held.size(); ++pitch) {
			if (held[pitch])
				stream.Add(clock, MIDIEvent::NoteOff(0, (u8)pitch, -1));
		}
		held.reset();
	}
}
