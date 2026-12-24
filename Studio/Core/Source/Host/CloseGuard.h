#pragma once

#include <utility>

namespace daw {
	class CloseGuard {
	public:
		~CloseGuard() { Release(); }

		void Hold(void* display, void* window);
		void Release();
		bool TakeRequest() { return std::exchange(mAsked, false); }
	private:
		void* mWindow = nullptr;
		bool mAsked = false;
	};
}
