#include "Host/CloseGuard.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <commctrl.h>

namespace daw {
	namespace {
		LRESULT CALLBACK Watch(HWND window, UINT message, WPARAM wide, LPARAM wider, UINT_PTR, DWORD_PTR asked) {
			if (message == WM_CLOSE) {
				*(bool*)asked = true;
				return 0;
			}
			return DefSubclassProc(window, message, wide, wider);
		}
	}

	void CloseGuard::Hold(void*, void* window) {
		Release();
		if (window && SetWindowSubclass((HWND)window, Watch, 1, (DWORD_PTR)&mAsked))
			mWindow = window;
	}

	void CloseGuard::Release() {
		if (mWindow && IsWindow((HWND)mWindow))
			RemoveWindowSubclass((HWND)mWindow, Watch, 1);
		mWindow = nullptr;
	}
}
