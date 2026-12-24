#pragma once

#include "Base/Types.h"

#include <atomic>
#include <vector>

namespace daw {
	class DeviceMonitor {
	public:
		virtual ~DeviceMonitor() = default;

		void Watch() { mLease.store(kLease, std::memory_order_relaxed); }

		bool IsWatched() {
			const u32 left = mLease.load(std::memory_order_relaxed);
			if (left > 0)
				mLease.store(left - 1, std::memory_order_relaxed);
			return left > 0;
		}
	private:
		static constexpr u32 kLease = 64;

		std::atomic<u32> mLease{0};
	};

	class AudioTap {
	public:
		explicit AudioTap(usize capacity) : mMask(capacity - 1), mLeft(capacity), mRight(capacity) {}

		void Write(const f32* left, const f32* right, u32 frames) {
			const u64 write = mWritten.load(std::memory_order_relaxed);
			for (u32 i = 0; i < frames; ++i) {
				mLeft[(write + i) & mMask].store(left[i], std::memory_order_relaxed);
				mRight[(write + i) & mMask].store(right[i], std::memory_order_relaxed);
			}
			mWritten.store(write + frames, std::memory_order_release);
		}

		void Read(f32* left, f32* right, usize frames, u64 end) const {
			for (usize i = 0; i < frames; ++i) {
				const bool exists = end + i >= frames;
				const usize at = (usize)(end - frames + i) & mMask;
				left[i] = exists ? mLeft[at].load(std::memory_order_relaxed) : 0.0f;
				right[i] = exists ? mRight[at].load(std::memory_order_relaxed) : 0.0f;
			}
		}

		u64 GetEnd() const { return mWritten.load(std::memory_order_acquire); }
		usize GetCapacity() const { return mMask + 1; }
	private:
		usize mMask;
		std::vector<std::atomic<f32>> mLeft;
		std::vector<std::atomic<f32>> mRight;
		std::atomic<u64> mWritten{0};
	};
}
