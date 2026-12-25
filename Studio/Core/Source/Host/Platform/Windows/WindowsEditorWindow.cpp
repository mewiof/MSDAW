#include "Host/EditorWindow.h"

#include "Base/Platform/Windows/WindowsText.h"
#include "Host/Platform/Windows/TitleBar.h"

#include <algorithm>
#include <bitset>
#include <cstdlib>
#include <string_view>

namespace daw {
	namespace {
		constexpr wchar_t kClassName[] = L"MSDAWPluginEditor";
		constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
		constexpr DWORD kResizableStyle = WS_THICKFRAME | WS_MAXIMIZEBOX;
		constexpr LONG kMaxSize = 32767;

		class DPIScope {
		public:
			explicit DPIScope(DPI_AWARENESS_CONTEXT context) : mBefore(SetThreadDpiAwarenessContext(context)) {}
			explicit DPIScope(HWND window) : DPIScope(GetWindowDpiAwarenessContext(window)) {}
			~DPIScope() {
				if (mBefore)
					SetThreadDpiAwarenessContext(mBefore);
			}
			DPIScope(const DPIScope&) = delete;
			DPIScope& operator=(const DPIScope&) = delete;
		private:
			DPI_AWARENESS_CONTEXT mBefore;
		};

		RECT GetFrame(HWND window, i32 width, i32 height) {
			RECT rect = {0, 0, width, height};
			AdjustWindowRectExForDpi(&rect, (DWORD)GetWindowLongPtrW(window, GWL_STYLE), FALSE, 0, GetDpiForWindow(window));
			return rect;
		}

		bool IsInFront() {
			DWORD process = 0;
			GetWindowThreadProcessId(GetForegroundWindow(), &process);
			return process == GetCurrentProcessId();
		}
	}

	struct EditorWindow::State {
		EditorClient& client;
		std::function<void(const EditorKey&)> onKey;
		HWND handle = nullptr;
		HWND owner = nullptr;
		bool native = true;
		bool placed = false;
		bool dragged = false;
		HWND view = nullptr;
		std::bitset<256> keys = {};

		static LRESULT CALLBACK Dispatch(HWND handle, UINT message, WPARAM first, LPARAM second);
		LRESULT OnMessage(UINT message, WPARAM first, LPARAM second);
		HWND FindView();
		void ReleaseKeys();
	};

	LRESULT CALLBACK EditorWindow::State::Dispatch(HWND handle, UINT message, WPARAM first, LPARAM second) {
		if (message == WM_NCCREATE) {
			auto* state = (State*)((const CREATESTRUCTW*)second)->lpCreateParams;
			state->handle = handle;
			SetWindowLongPtrW(handle, GWLP_USERDATA, (LONG_PTR)state);
		}
		if (auto* state = (State*)GetWindowLongPtrW(handle, GWLP_USERDATA))
			return state->OnMessage(message, first, second);
		return DefWindowProcW(handle, message, first, second);
	}

	EditorWindow::EditorWindow(EditorClient& client, const std::string& title, const EditorOptions& options) : mState(new State{client, options.onKey, nullptr, (HWND)options.owner, options.native}) {
		static const ATOM windowClass = [] {
			WNDCLASSEXW description = {};
			description.cbSize = sizeof(description);
			description.lpfnWndProc = &State::Dispatch;
			description.hInstance = GetModuleHandleW(nullptr);
			description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
			description.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
			description.lpszClassName = kClassName;
			return RegisterClassExW(&description);
		}();
		(void)windowClass;
		const DPIScope scope(mState->native ? DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 : DPI_AWARENESS_CONTEXT_UNAWARE);
		RECT place = {CW_USEDEFAULT, CW_USEDEFAULT, 0, 0};
		if (options.position) {
			const POINT corner = {(*options.position)[0], (*options.position)[1]};
			if (MonitorFromPoint({corner.x + 40, corner.y + 10}, MONITOR_DEFAULTTONULL)) {
				place.left = corner.x;
				place.top = corner.y;
				mState->placed = true;
			}
		} else if (RECT owner; mState->owner && GetWindowRect(mState->owner, &owner)) {
			place.left = owner.left + (owner.right - owner.left) / 4;
			place.top = owner.top + (owner.bottom - owner.top) / 4;
		}
		CreateWindowExW(0, kClassName, ToWide(title).c_str(), kStyle, place.left, place.top, 400, 300, mState->owner, nullptr, GetModuleHandleW(nullptr), mState.get());
	}

	EditorWindow::~EditorWindow() {
		if (!mState->handle)
			return;
		mState->ReleaseKeys();
		const HWND handle = mState->handle;
		const bool wasActive = GetActiveWindow() == handle;
		SetWindowLongPtrW(handle, GWLP_USERDATA, 0);
		// hide 1st, closing an active owned window can minimize the app
		ShowWindow(handle, SW_HIDE);
		DestroyWindow(handle);
		if (mState->owner && wasActive)
			SetActiveWindow(mState->owner);
	}

	void* EditorWindow::GetHandle() const {
		return mState->handle;
	}

	EditorWindow::Scope::Scope(const EditorWindow& window) {
		if (window.mState->handle)
			mBefore = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(window.mState->handle));
	}

	EditorWindow::Scope::~Scope() {
		if (mBefore)
			SetThreadDpiAwarenessContext((DPI_AWARENESS_CONTEXT)mBefore);
	}

	f32 EditorWindow::GetScale() const {
		return mState->native && mState->handle ? (f32)GetDpiForWindow(mState->handle) / 96.0f : 1.0f;
	}

	void EditorWindow::Resize(i32 width, i32 height) {
		if (!mState->handle || width <= 0 || height <= 0)
			return;
		const DPIScope scope(mState->handle);
		const RECT frame = GetFrame(mState->handle, width, height);
		SetWindowPos(mState->handle, nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
	}

	std::array<i32, 2> EditorWindow::GetSize() const {
		RECT rect = {};
		if (mState->handle) {
			const DPIScope scope(mState->handle);
			GetClientRect(mState->handle, &rect);
		}
		return {(i32)rect.right, (i32)rect.bottom};
	}

	void EditorWindow::SetResizable(bool resizable) {
		if (!mState->handle)
			return;
		const DPIScope scope(mState->handle);
		const std::array<i32, 2> size = GetSize();
		SetWindowLongPtrW(mState->handle, GWL_STYLE, resizable ? kStyle | kResizableStyle : kStyle);
		const RECT frame = GetFrame(mState->handle, size[0], size[1]);
		SetWindowPos(mState->handle, nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_NOSENDCHANGING);
	}

	void EditorWindow::Show() {
		if (!mState->handle)
			return;
		mState->FindView();
		{
			const DPIScope scope(mState->handle);
			RECT rect = {};
			GetWindowRect(mState->handle, &rect);
			const i32 width = rect.right - rect.left;
			const i32 height = rect.bottom - rect.top;
			i32 left = rect.left;
			i32 top = rect.top;
			if (RECT owner; !mState->placed && mState->owner && GetWindowRect(mState->owner, &owner)) {
				left = (owner.left + owner.right - width) / 2;
				top = (owner.top + owner.bottom - height) / 2;
			}
			MONITORINFO monitor = {};
			monitor.cbSize = sizeof(monitor);
			if (GetMonitorInfoW(MonitorFromWindow(mState->placed || !mState->owner ? mState->handle : mState->owner, MONITOR_DEFAULTTONEAREST), &monitor)) {
				left = std::max(std::min(left, (i32)monitor.rcWork.right - width), (i32)monitor.rcWork.left);
				top = std::max(std::min(top, (i32)monitor.rcWork.bottom - height), (i32)monitor.rcWork.top);
			}
			mState->placed = true;
			SetWindowPos(mState->handle, nullptr, left, top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		}
		if (IsInFront())
			Focus();
		else
			ShowWindow(mState->handle, SW_SHOWNOACTIVATE);
		UpdateWindow(mState->handle);
	}

	void EditorWindow::Focus() {
		if (!mState->handle)
			return;
		ShowWindow(mState->handle, IsIconic(mState->handle) ? SW_RESTORE : SW_SHOW);
		SetForegroundWindow(mState->handle);
		SetFocus(mState->handle);
	}

	void EditorWindow::FollowChild() {
		if (!mState->handle || mState->dragged || IsIconic(mState->handle) || IsZoomed(mState->handle))
			return;
		const DPIScope scope(mState->handle);
		const HWND view = mState->FindView();
		RECT rect = {};
		if (!view || !GetClientRect(view, &rect) || rect.right <= 0 || rect.bottom <= 0)
			return;
		const std::array<i32, 2> size = GetSize();
		if (std::abs(size[0] - (i32)rect.right) > 1 || std::abs(size[1] - (i32)rect.bottom) > 1)
			Resize(rect.right, rect.bottom);
	}

	std::array<i32, 2> EditorWindow::GetPosition() const {
		RECT rect = {};
		if (mState->handle) {
			const DPIScope scope(mState->handle);
			GetWindowRect(mState->handle, &rect);
		}
		return {(i32)rect.left, (i32)rect.top};
	}

	// text fields/tooltips can be children too, the view is the oldest
	HWND EditorWindow::State::FindView() {
		if (!view || GetParent(view) != handle)
			view = GetWindow(handle, GW_CHILD);
		return view;
	}

	// a key up goes to the window with the focus
	void EditorWindow::State::ReleaseKeys() {
		for (u32 code = 0; code < keys.size(); ++code) {
			if (keys.test(code) && onKey)
				onKey({code, false});
		}
		keys.reset();
	}

	LRESULT EditorWindow::State::OnMessage(UINT message, WPARAM first, LPARAM second) {
		switch (message) {
		case WM_KILLFOCUS:
			ReleaseKeys();
			break;
		case WM_GETMINMAXINFO:
			// views can be larger than the screen
			((MINMAXINFO*)second)->ptMaxTrackSize = {kMaxSize, kMaxSize};
			return 0;
		case WM_WINDOWPOSCHANGING: {
			// maximize/snap/restore don't send WM_SIZING
			WINDOWPOS& place = *(WINDOWPOS*)second;
			if ((place.flags & SWP_NOSIZE) != 0 || IsIconic(handle) || (GetWindowLongPtrW(handle, GWL_STYLE) & WS_THICKFRAME) == 0)
				break;
			const RECT frame = GetFrame(handle, 0, 0);
			const i32 width = place.cx - (frame.right - frame.left);
			const i32 height = place.cy - (frame.bottom - frame.top);
			if (width <= 0 || height <= 0)
				break;
			std::array<i32, 2> size = client.FitEditorSize(width, height);
			// a fixed ratio can need more than there is
			if (const f64 scale = std::min((f64)width / size[0], (f64)height / size[1]); scale < 1.0)
				size = client.FitEditorSize((i32)(size[0] * scale), (i32)(size[1] * scale));
			place.cx += size[0] - width;
			place.cy += size[1] - height;
			break;
		}
		case WM_CLOSE:
			// may delete this
			client.OnEditorClosed();
			return 0;
		case WM_DESTROY:
			SetWindowLongPtrW(handle, GWLP_USERDATA, 0);
			handle = nullptr;
			client.OnEditorClosed();
			return 0;
		case WM_SIZE:
			if (first != SIZE_MINIMIZED)
				client.OnEditorResized(LOWORD(second), HIWORD(second));
			return 0;
		case WM_SIZING: {
			RECT& rect = *(RECT*)second;
			const RECT frame = GetFrame(handle, 0, 0);
			const i32 extraWidth = frame.right - frame.left;
			const i32 extraHeight = frame.bottom - frame.top;
			const std::array<i32, 2> size = client.FitEditorSize(rect.right - rect.left - extraWidth, rect.bottom - rect.top - extraHeight);
			if (first == WMSZ_LEFT || first == WMSZ_TOPLEFT || first == WMSZ_BOTTOMLEFT)
				rect.left = rect.right - size[0] - extraWidth;
			else
				rect.right = rect.left + size[0] + extraWidth;
			if (first == WMSZ_TOP || first == WMSZ_TOPLEFT || first == WMSZ_TOPRIGHT)
				rect.top = rect.bottom - size[1] - extraHeight;
			else
				rect.bottom = rect.top + size[1] + extraHeight;
			return TRUE;
		}
		case WM_NCLBUTTONDOWN:
			StartTitleDrag(handle, first);
			break;
		case WM_ENTERSIZEMOVE:
			dragged = true;
			break;
		case WM_EXITSIZEMOVE:
			dragged = false;
			break;
		case WM_DPICHANGED: {
			const RECT& wanted = *(const RECT*)second;
			SetWindowPos(handle, nullptr, wanted.left, wanted.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
			client.OnEditorScaled((f32)HIWORD(first) / 96.0f);
			return 0;
		}
		case WM_KEYDOWN:
		case WM_KEYUP: {
			const bool repeats = message == WM_KEYDOWN && (second & (1 << 30)) != 0;
			const auto isHeld = [](int key) { return GetKeyState(key) < 0; };
			keys.set(first & 255, message == WM_KEYDOWN);
			if (onKey && !repeats)
				onKey({(u32)first, message == WM_KEYDOWN, isHeld(VK_CONTROL), isHeld(VK_SHIFT), isHeld(VK_MENU)});
			return 0;
		}
		default:
			break;
		}
		return DefWindowProcW(handle, message, first, second);
	}

	bool EditorWindow::HasFocus() {
		const HWND window = GetActiveWindow();
		wchar_t name[32] = {};
		if (!window || !GetClassNameW(window, name, (int)std::size(name)))
			return false;
		// plugins make windows with the instance of their file
		return std::wstring_view(name) == kClassName || (HINSTANCE)GetWindowLongPtrW(window, GWLP_HINSTANCE) != GetModuleHandleW(nullptr);
	}

	void EditorWindow::Pump() {
		for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);)
			DispatchMessageW(&message);
	}

	void EditorWindow::Update() {}
}
