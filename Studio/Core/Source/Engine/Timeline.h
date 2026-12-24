#pragma once

#include "Base/Types.h"

#include <algorithm>
#include <array>

namespace daw {
	struct TimelineEntry {
		u64 clock = 0;
		i64 frame = 0;
		bool playing = false;
		bool jumped = false;

		i64 GetFrame(u64 at) const { return playing ? frame + (i64)(at - clock) : frame; }
	};

	class Timeline {
	public:
		void Add(const TimelineEntry& entry) {
			if (mCount > 0 && Get(mCount - 1).clock == entry.clock) {
				const bool jumped = Get(mCount - 1).jumped;
				Edit(mCount - 1) = entry;
				Edit(mCount - 1).jumped |= jumped && entry.playing;
				return;
			}
			if (mCount == kCapacity) {
				++mFirst;
				--mCount;
			}
			Edit(mCount++) = entry;
		}

		template <typename Visit>
		void ForEach(u64 clock, u32 frames, Visit&& visit) const {
			u32 index = Find(clock);
			u32 from = 0;
			while (from < frames) {
				const bool last = index + 1 >= mCount;
				const u32 to = last ? frames : (u32)std::min<u64>(Get(index + 1).clock - clock, frames);
				if (to > from)
					visit(Get(index), from, to);
				from = to;
				++index;
			}
		}

		const TimelineEntry& At(u64 clock) const { return Get(Find(clock)); }
		const TimelineEntry& GetLast() const { return Get(mCount - 1); }

		template <typename Convert>
		void Renumber(Convert&& convert) {
			for (u32 i = 0; i < mCount; ++i)
				Edit(i).frame = convert(Get(i).frame);
		}

		void Clear() { mCount = 0; }
	private:
		static constexpr u32 kCapacity = 128;

		const TimelineEntry& Get(u32 index) const { return mEntries[(mFirst + index) % kCapacity]; }
		TimelineEntry& Edit(u32 index) { return mEntries[(mFirst + index) % kCapacity]; }
		u32 Find(u64 clock) const {
			u32 index = mCount - 1;
			while (index > 0 && Get(index).clock > clock)
				--index;
			return index;
		}

		std::array<TimelineEntry, kCapacity> mEntries;
		u32 mFirst = 0;
		u32 mCount = 0;
	};
}
