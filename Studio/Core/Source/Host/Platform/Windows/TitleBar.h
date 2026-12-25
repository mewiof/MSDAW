#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace daw {
	// for WM_NCLBUTTONDOWN. Windows waits up to 500 ms for the 1st move otherwise
	inline void StartTitleDrag(HWND window, WPARAM place) {
		POINT at = {};
		if (place != HTCAPTION || !GetCursorPos(&at) || !ScreenToClient(window, &at))
			return;
		PostMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y));
	}
}
