#include "Base/ID.h"

#include <atomic>

namespace daw {
	static std::atomic<u64> sNextID{1};

	u64 AllocateID() {
		return sNextID.fetch_add(1, std::memory_order_relaxed);
	}
}
