#include "Host/SystemLoop.h"

#include "Host/Platform/Windows/TitleBar.h"

#include <array>
#include <utility>

#include <commctrl.h>

namespace daw {
	namespace {
		constexpr UINT_PTR kWatch = 2;
		constexpr DWORD kWakeMilliseconds = 15;

		HWND sWindow = nullptr;
		std::array<HWINEVENTHOOK, 2> sHooks = {};
		HANDLE sWake = nullptr;

		void CALLBACK Wake(void* window, BOOLEAN) {
			PostMessageW((HWND)window, WM_NULL, 0, 0);
		}

		void CALLBACK Enter(HWINEVENTHOOK, DWORD, HWND window, LONG, LONG, DWORD, DWORD) {
			if (window == sWindow || sWake)
				return;
			// after a blink of a caret/the taskbar button menus sleep through timers until the next message
			if (CreateTimerQueueTimer(&sWake, nullptr, Wake, sWindow, kWakeMilliseconds, kWakeMilliseconds, WT_EXECUTEINTIMERTHREAD))
				SendMessageW(sWindow, WM_ENTERSIZEMOVE, 0, 0);
		}

		LRESULT CALLBACK Watch(HWND window, UINT message, WPARAM wide, LPARAM wider, UINT_PTR, DWORD_PTR) {
			if (message == WM_NCLBUTTONDOWN)
				StartTitleDrag(window, wide);
			return DefSubclassProc(window, message, wide, wider);
		}
	}

	void SystemLoop::Hold(void* window) {
		Release();
		if (!window || !SetWindowSubclass((HWND)window, Watch, kWatch, 0))
			return;
		sWindow = (HWND)window;
		const auto listen = [](DWORD event) { return SetWinEventHook(event, event, nullptr, Enter, GetCurrentProcessId(), GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT); };
		sHooks = {listen(EVENT_SYSTEM_MOVESIZESTART), listen(EVENT_SYSTEM_MENUPOPUPSTART)};
	}

	void SystemLoop::Release() {
		if (!sWindow)
			return;
		for (const HWINEVENTHOOK hook : std::exchange(sHooks, {}))
			UnhookWinEvent(hook);
		Leave();
		if (IsWindow(sWindow))
			RemoveWindowSubclass(sWindow, Watch, kWatch);
		sWindow = nullptr;
	}

	void SystemLoop::Leave() {
		if (!sWake)
			return;
		(void)DeleteTimerQueueTimer(nullptr, std::exchange(sWake, nullptr), INVALID_HANDLE_VALUE);
		SendMessageW(sWindow, WM_EXITSIZEMOVE, 0, 0);
	}
}
