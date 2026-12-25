#pragma once

#include "Base/Types.h"

#include <atomic>
#include <bit>
#include <vector>

namespace daw {
	class ValueBoard {
	public:
		void Resize(u32 count) {
			mValues = std::vector<std::atomic<f64>>(count);
			mChanged = std::vector<std::atomic<u64>>((count + 63) / 64);
		}

		void Set(u32 index, f64 value) {
			if (index >= mValues.size())
				return;
			mValues[index].store(value, std::memory_order_relaxed);
			mChanged[index / 64].fetch_or(1ull << (index % 64), std::memory_order_release);
			mAny.store(true, std::memory_order_release);
		}

		bool HasNews() const { return mAny.load(std::memory_order_relaxed); }

		template <typename Visit>
		void Take(Visit&& visit) {
			if (!mAny.load(std::memory_order_relaxed) || !mAny.exchange(false, std::memory_order_acquire))
				return;
			for (usize word = 0; word < mChanged.size(); ++word) {
				if (mChanged[word].load(std::memory_order_relaxed) == 0)
					continue;
				for (u64 bits = mChanged[word].exchange(0, std::memory_order_acquire); bits != 0; bits &= bits - 1) {
					const u32 index = (u32)word * 64 + (u32)std::countr_zero(bits);
					visit(index, mValues[index].load(std::memory_order_relaxed));
				}
			}
		}
	private:
		std::vector<std::atomic<f64>> mValues;
		std::vector<std::atomic<u64>> mChanged;
		std::atomic<bool> mAny{false};
	};
}
