#pragma once

#include "Base/Types.h"

#include <array>
#include <atomic>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

namespace daw {
	// 1 writer thread, 1 reader thread
	template <typename T, usize Capacity>
	class RingQueue {
		static_assert(std::is_trivially_copyable_v<T>);
		static_assert((Capacity & (Capacity - 1)) == 0, "must be a power of 2");
	public:
		bool Push(const T& item) {
			const usize write = mWrite.load(std::memory_order_relaxed);
			if (write - mRead.load(std::memory_order_acquire) == Capacity)
				return false;
			mItems[write & (Capacity - 1)] = item;
			mWrite.store(write + 1, std::memory_order_release);
			return true;
		}

		bool Pop(T& out) {
			const usize read = mRead.load(std::memory_order_relaxed);
			if (read == mWrite.load(std::memory_order_acquire))
				return false;
			out = mItems[read & (Capacity - 1)];
			mRead.store(read + 1, std::memory_order_release);
			return true;
		}

		bool IsFull() const { return mWrite.load(std::memory_order_relaxed) - mRead.load(std::memory_order_acquire) == Capacity; }

		const T* Peek() const {
			const usize read = mRead.load(std::memory_order_relaxed);
			return read == mWrite.load(std::memory_order_acquire) ? nullptr : &mItems[read & (Capacity - 1)];
		}
	private:
		std::array<T, Capacity> mItems{};
		alignas(64) std::atomic<usize> mWrite{0};
		alignas(64) std::atomic<usize> mRead{0};
	};

	// not for the audio thread (locks)
	template <typename T>
	class Mailbox {
	public:
		void Post(T item) {
			const std::lock_guard lock(mMutex);
			mItems.push_back(std::move(item));
		}

		std::vector<T> Take() {
			std::vector<T> items;
			const std::lock_guard lock(mMutex);
			items.swap(mItems);
			return items;
		}
	private:
		std::mutex mMutex;
		std::vector<T> mItems;
	};
}
