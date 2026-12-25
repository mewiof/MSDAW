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

		// what played at the old tempo doesn't run 1:1 in new frames, 1 entry per step stays close
		template <typename Convert>
		void Renumber(u64 clock, u32 frames, Convert&& convert) {
			const Timeline before = *this;
			const u32 step = std::max(frames / (kCapacity / 2), kSmallestStep);
			Clear();
			before.ForEach(clock, frames, [&](const TimelineEntry& entry, u32 from, u32 to) {
				for (u32 at = from; at < to; at += step)
					Add({clock + at, convert(entry.GetFrame(clock + at)), entry.playing, entry.jumped && entry.clock == clock + at});
			});
		}

		void Clear() { mCount = 0; }
	private:
		static constexpr u32 kCapacity = 128;
		static constexpr u32 kSmallestStep = 256;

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
