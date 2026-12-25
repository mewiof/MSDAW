#include "Host/EditorWindow.h"

#include "Host/Platform/Linux/LinuxRunLoop.h"
#include "Host/Platform/Linux/X11.h"

#include <algorithm>
#include <bitset>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <string_view>
#include <utility>
#include <vector>

namespace daw {
	namespace {
		using Clock = std::chrono::steady_clock;
		constexpr std::chrono::milliseconds kRest(500);

		constexpr long kEmbedded = 0;
		constexpr long kActivated = 1;
		constexpr long kDeactivated = 2;
		constexpr long kFocusIn = 4;
		constexpr long kFocusOut = 5;

		struct Rect {
			i32 left = 0;
			i32 top = 0;
			i32 width = 0;
			i32 height = 0;
		};

		class Desktop {
		public:
			explicit Desktop(const X11& api) : x(api), display(api.display), root(api.XDefaultRootWindow(api.display)) {}

			const X11& x;
			::Display* const display;
			const ::Window root;

			Atom GetAtom(const char* name) const { return x.XInternAtom(display, name, False); }

			std::vector<long> ReadLongs(::Window window, const char* property, long most) const {
				Atom type = 0;
				int format = 0;
				unsigned long count = 0;
				unsigned long left = 0;
				unsigned char* data = nullptr;
				std::vector<long> values;
				if (x.XGetWindowProperty(display, window, GetAtom(property), 0, most, False, AnyPropertyType, &type, &format, &count, &left, &data) == 0 && data && format == 32)
					values.assign((const long*)data, (const long*)data + count);
				if (data)
					x.XFree(data);
				return values;
			}

			void Send(::Window to, ::Window about, const char* type, std::array<long, 5> values, long mask = NoEventMask) const {
				XEvent event = {};
				event.xclient.type = ClientMessage;
				event.xclient.window = about;
				event.xclient.message_type = GetAtom(type);
				event.xclient.format = 32;
				std::ranges::copy(values, event.xclient.data.l);
				x.XSendEvent(display, to, False, mask, &event);
			}

			Rect GetRect(::Window window) const {
				::Window parent = 0;
				::Window child = 0;
				Rect rect;
				unsigned width = 0;
				unsigned height = 0;
				unsigned border = 0;
				unsigned depth = 0;
				if (!x.XGetGeometry(display, window, &parent, &rect.left, &rect.top, &width, &height, &border, &depth))
					return {};
				x.XTranslateCoordinates(display, window, root, 0, 0, &rect.left, &rect.top, &child);
				rect.width = (i32)width;
				rect.height = (i32)height;
				return rect;
			}

			Rect GetWorkArea() const {
				const std::vector<long> desktop = ReadLongs(root, "_NET_CURRENT_DESKTOP", 1);
				const std::vector<long> areas = ReadLongs(root, "_NET_WORKAREA", 4 * 64);
				const usize at = desktop.empty() ? 0 : (usize)desktop[0] * 4;
				if (at + 4 > areas.size())
					return GetRect(root);
				return {(i32)areas[at], (i32)areas[at + 1], (i32)areas[at + 2], (i32)areas[at + 3]};
			}

			f32 GetScale() const {
				const char* resources = x.XResourceManagerString(display);
				const std::string_view text = resources ? resources : "";
				constexpr std::string_view kName = "Xft.dpi:";
				const usize name = text.find(kName);
				if (name == std::string_view::npos)
					return 1.0f;
				const usize begin = std::min(text.find_first_not_of(" \t", name + kName.size()), text.size());
				f32 dpi = 0.0f;
				std::from_chars(text.data() + begin, text.data() + text.size(), dpi);
				return dpi >= 48.0f ? dpi / 96.0f : 1.0f;
			}
		};

		const Desktop* sDesktop = nullptr;

		u32 TranslateSymbol(KeySym key) {
			if (key >= XK_a && key <= XK_z)
				return 'A' + (u32)(key - XK_a);
			if (key >= XK_0 && key <= XK_9)
				return '0' + (u32)(key - XK_0);
			if (key >= XK_F1 && key <= XK_F12)
				return 0x70 + (u32)(key - XK_F1);
			switch (key) {
			case XK_BackSpace:
				return 0x08;
			case XK_Tab:
				return 0x09;
			case XK_Return:
			case XK_KP_Enter:
				return 0x0D;
			case XK_Escape:
				return 0x1B;
			case XK_space:
				return 0x20;
			case XK_Delete:
				return 0x2E;
			case XK_comma:
				return 0xBC;
			default:
				return 0;
			}
		}

		u32 TranslateKey(unsigned key) {
			u32 code = 0;
			// non-Latin layouts have Latin letters in another group
			for (unsigned i = 0; i < 8 && code == 0; ++i)
				code = TranslateSymbol(sDesktop->x.XkbKeycodeToKeysym(sDesktop->display, (KeyCode)key, i / 2, i % 2));
			return code;
		}
	}

	struct EditorWindow::State {
		EditorClient& client;
		std::function<void(const EditorKey&)> onKey;
		::Window owner = 0;
		bool native = true;
		::Window handle = 0;
		std::array<i32, 2> size = {400, 300};
		std::array<i32, 2> refused = {};
		struct Child {
			::Window window = 0;
			std::array<i32, 2> size = {};
		};
		std::vector<Child> children = {};
		::Window view = 0;
		bool resizable = false;
		bool placed = false;
		unsigned long request = 0;
		Clock::time_point resized = {};
		std::bitset<256> keys = {};
		bool focused = false;

		static inline std::vector<State*> sWindows;

		static void Dispatch(const XEvent& event);
		void OnEvent(const XEvent& event);
		void OnMessage(const XClientMessageEvent& event);
		void OnResize(const XConfigureEvent& event);
		void OnKey(const XKeyEvent& event);
		void ReleaseKeys();
		void OnFocus(const XFocusChangeEvent& event);
		void RemoveChild(::Window window);
		void EmbedView();
		void SendToView(long message) const { sDesktop->Send(view, view, "_XEMBED", {CurrentTime, message, 0, (long)handle, 0}); }
		void WriteHints() const;
		void Resize(i32 width, i32 height);
	};

	void EditorWindow::State::Dispatch(const XEvent& event) {
		for (State* state : std::vector(sWindows)) {
			if (std::ranges::find(sWindows, state) == sWindows.end())
				continue;
			if (event.xany.window == state->handle)
				state->OnEvent(event);
			else if (event.type == DestroyNotify && event.xdestroywindow.window == state->owner)
				state->client.OnEditorClosed();
		}
	}

	void EditorWindow::State::OnEvent(const XEvent& event) {
		switch (event.type) {
		case ClientMessage:
			OnMessage(event.xclient);
			break;
		case ConfigureNotify:
			if (event.xconfigure.window == handle) {
				OnResize(event.xconfigure);
			} else if (const auto child = std::ranges::find(children, event.xconfigure.window, &Child::window); child != children.end()) {
				child->size = {event.xconfigure.width, event.xconfigure.height};
				EmbedView();
			}
			break;
		case CreateNotify:
			children.push_back({event.xcreatewindow.window, {event.xcreatewindow.width, event.xcreatewindow.height}});
			EmbedView();
			break;
		case ReparentNotify:
			RemoveChild(event.xreparent.window);
			if (event.xreparent.window != handle && event.xreparent.parent == handle) {
				const Rect rect = sDesktop->GetRect(event.xreparent.window);
				children.push_back({event.xreparent.window, {rect.width, rect.height}});
				EmbedView();
			}
			break;
		case DestroyNotify:
			RemoveChild(event.xdestroywindow.window);
			break;
		case FocusIn:
		case FocusOut:
			OnFocus(event.xfocus);
			break;
		case KeyPress:
		case KeyRelease:
			OnKey(event.xkey);
			break;
		default:
			break;
		}
	}

	void EditorWindow::State::OnMessage(const XClientMessageEvent& event) {
		if (event.message_type != sDesktop->GetAtom("WM_PROTOCOLS"))
			return;
		const auto protocol = (Atom)event.data.l[0];
		if (protocol == sDesktop->GetAtom("_NET_WM_PING"))
			sDesktop->Send(sDesktop->root, sDesktop->root, "WM_PROTOCOLS", {event.data.l[0], event.data.l[1], event.data.l[2], 0, 0}, SubstructureNotifyMask | SubstructureRedirectMask);
		else if (protocol == sDesktop->GetAtom("WM_DELETE_WINDOW"))
			client.OnEditorClosed();
	}

	void EditorWindow::State::OnResize(const XConfigureEvent& event) {
		const std::array<i32, 2> now = {event.width, event.height};
		if (event.serial < request || now == size)
			return;
		size = now;
		resized = Clock::now();
		const std::array<i32, 2> fitted = resizable ? client.FitEditorSize(now[0], now[1]) : now;
		// window manager may refuse the size (endless loop)
		if (fitted != now && now != refused) {
			refused = now;
			Resize(fitted[0], fitted[1]);
		} else {
			client.OnEditorResized(now[0], now[1]);
		}
	}

	void EditorWindow::State::OnKey(const XKeyEvent& event) {
		const bool down = event.type == KeyPress;
		const usize at = event.keycode & 255;
		const bool repeats = down && keys.test(at);
		keys.set(at, down);
		const u32 code = TranslateKey(event.keycode);
		if (onKey && !repeats && code != 0)
			onKey({code, down, (event.state & ControlMask) != 0, (event.state & ShiftMask) != 0, (event.state & Mod1Mask) != 0});
	}

	// a key up goes to the window with the focus
	void EditorWindow::State::ReleaseKeys() {
		for (unsigned key = 0; key < keys.size(); ++key) {
			const u32 code = keys.test(key) ? TranslateKey(key) : 0;
			if (onKey && code != 0)
				onKey({code, false});
		}
		keys.reset();
	}

	void EditorWindow::State::OnFocus(const XFocusChangeEvent& event) {
		if (event.mode == NotifyGrab || event.mode == NotifyUngrab)
			return;
		ReleaseKeys();
		if (event.detail != NotifyInferior)
			focused = event.type == FocusIn && event.detail <= NotifyNonlinearVirtual;
		// without a grab, keys go to the window under the pointer
		const bool own = event.type == FocusIn && event.detail != NotifyVirtual && event.detail != NotifyNonlinearVirtual;
		sDesktop->x.XUngrabKey(sDesktop->display, AnyKey, AnyModifier, handle);
		for (unsigned key = 8; own && key < 256; ++key) {
			// never grab modifiers (breaks Alt+F4)
			if (TranslateKey(key) != 0)
				sDesktop->x.XGrabKey(sDesktop->display, (int)key, AnyModifier, handle, False, GrabModeAsync, GrabModeAsync);
		}
		if (!view || event.detail == NotifyInferior)
			return;
		SendToView(event.type == FocusIn ? kActivated : kDeactivated);
		SendToView(event.type == FocusIn ? kFocusIn : kFocusOut);
	}

	void EditorWindow::State::RemoveChild(::Window window) {
		if (std::erase_if(children, [&](const Child& child) { return child.window == window; }) > 0)
			EmbedView();
	}

	// text fields/tooltips can be children too, the view is the oldest with a size
	void EditorWindow::State::EmbedView() {
		auto found = std::ranges::find_if(children, [](const Child& child) { return child.size[0] > 1 && child.size[1] > 1; });
		if (found == children.end())
			found = children.begin();
		const ::Window wanted = found != children.end() ? found->window : 0;
		if (std::exchange(view, wanted) == wanted || !wanted)
			return;
		SendToView(kEmbedded);
		const std::vector<long> info = sDesktop->ReadLongs(view, "_XEMBED_INFO", 2);
		if (info.size() == 2 && (info[1] & 1) != 0)
			sDesktop->x.XMapWindow(sDesktop->display, view);
	}

	void EditorWindow::State::WriteHints() const {
		XSizeHints hints = {};
		hints.flags = PMinSize | (placed ? USPosition | PPosition : 0) | (resizable ? 0 : PMaxSize);
		hints.min_width = resizable ? 40 : size[0];
		hints.min_height = resizable ? 40 : size[1];
		hints.max_width = size[0];
		hints.max_height = size[1];
		sDesktop->x.XSetWMNormalHints(sDesktop->display, handle, &hints);
	}

	void EditorWindow::State::Resize(i32 width, i32 height) {
		if (!handle || width <= 0 || height <= 0 || size == std::array<i32, 2>{width, height})
			return;
		size = {width, height};
		resized = Clock::now();
		WriteHints();
		request = NextRequest(sDesktop->display);
		sDesktop->x.XResizeWindow(sDesktop->display, handle, (unsigned)width, (unsigned)height);
		sDesktop->x.XSync(sDesktop->display, False);
		client.OnEditorResized(width, height);
	}

	EditorWindow::EditorWindow(EditorClient& client, const std::string& title, const EditorOptions& options) : mState(new State{client, options.onKey, (::Window)options.owner, options.native}) {
		const X11* api = X11::Get();
		if (!api)
			return;
		if (!sDesktop)
			sDesktop = new Desktop(*api);
		const X11& x = *api;
		::Display* const display = sDesktop->display;
		Rect place;
		if (options.position) {
			const Rect screen = sDesktop->GetRect(sDesktop->root);
			const auto [left, top] = *options.position;
			mState->placed = left > -40 && top > -10 && left + 40 < screen.width && top + 10 < screen.height;
			if (mState->placed)
				place = {left, top};
		}
		XSetWindowAttributes attributes = {};
		attributes.event_mask = StructureNotifyMask | SubstructureNotifyMask | FocusChangeMask | KeyPressMask | KeyReleaseMask;
		mState->handle = x.XCreateWindow(display, sDesktop->root, place.left, place.top, (unsigned)mState->size[0], (unsigned)mState->size[1], 0, CopyFromParent, InputOutput, nullptr, CWBackPixel | CWEventMask, &attributes);
		State::sWindows.push_back(mState.get());
		const ::Window handle = mState->handle;

		x.XStoreName(display, handle, title.c_str());
		x.XChangeProperty(display, handle, sDesktop->GetAtom("_NET_WM_NAME"), sDesktop->GetAtom("UTF8_STRING"), 8, PropModeReplace, (const unsigned char*)title.data(), (int)title.size());
		Atom protocols[] = {sDesktop->GetAtom("WM_DELETE_WINDOW"), sDesktop->GetAtom("_NET_WM_PING")};
		x.XSetWMProtocols(display, handle, protocols, 2);
		if (mState->owner) {
			x.XSetTransientForHint(display, handle, mState->owner);
			x.XSelectInput(display, mState->owner, StructureNotifyMask);
		}
		mState->WriteHints();
		x.XSync(display, False);
	}

	EditorWindow::~EditorWindow() {
		if (!mState->handle)
			return;
		mState->ReleaseKeys();
		std::erase(State::sWindows, mState.get());
		sDesktop->x.XDestroyWindow(sDesktop->display, mState->handle);
		sDesktop->x.XSync(sDesktop->display, False);
	}

	EditorWindow::Scope::Scope(const EditorWindow&) {}

	EditorWindow::Scope::~Scope() {
		mBefore = nullptr;
	}

	void* EditorWindow::GetHandle() const {
		return (void*)mState->handle;
	}

	f32 EditorWindow::GetScale() const {
		return mState->native && mState->handle ? sDesktop->GetScale() : 1.0f;
	}

	void EditorWindow::Resize(i32 width, i32 height) {
		mState->Resize(width, height);
	}

	std::array<i32, 2> EditorWindow::GetSize() const {
		return mState->handle ? mState->size : std::array<i32, 2>{};
	}

	void EditorWindow::SetResizable(bool resizable) {
		mState->resizable = resizable;
		if (mState->handle)
			mState->WriteHints();
	}

	void EditorWindow::Show() {
		if (!mState->handle)
			return;
		const X11& x = sDesktop->x;
		const ::Window handle = mState->handle;
		Rect place = sDesktop->GetRect(handle);
		if (!mState->placed && mState->owner) {
			const Rect owner = sDesktop->GetRect(mState->owner);
			place.left = owner.left + (owner.width - mState->size[0]) / 2;
			place.top = owner.top + (owner.height - mState->size[1]) / 2;
			mState->placed = true;
		}
		if (mState->placed) {
			const Rect area = sDesktop->GetWorkArea();
			place.left = std::max(std::min(place.left, area.left + area.width - mState->size[0]), area.left);
			place.top = std::max(std::min(place.top, area.top + area.height - mState->size[1]), area.top);
			mState->WriteHints();
			x.XMoveWindow(sDesktop->display, handle, place.left, place.top);
		}
		::Window front = 0;
		int revert = 0;
		x.XGetInputFocus(sDesktop->display, &front, &revert);
		const bool active = !mState->owner || front == mState->owner || std::ranges::any_of(State::sWindows, [&](const State* state) { return state->handle == front; });
		if (active) {
			Focus();
			return;
		}
		const long never = 0;
		x.XChangeProperty(sDesktop->display, handle, sDesktop->GetAtom("_NET_WM_USER_TIME"), XA_CARDINAL, 32, PropModeReplace, (const unsigned char*)&never, 1);
		x.XMapWindow(sDesktop->display, handle);
		x.XSync(sDesktop->display, False);
	}

	void EditorWindow::Focus() {
		if (!mState->handle)
			return;
		sDesktop->x.XMapRaised(sDesktop->display, mState->handle);
		sDesktop->Send(sDesktop->root, mState->handle, "_NET_ACTIVE_WINDOW", {1, CurrentTime, 0, 0, 0}, SubstructureNotifyMask | SubstructureRedirectMask);
		sDesktop->x.XSync(sDesktop->display, False);
	}

	void EditorWindow::FollowChild() {
		const State& state = *mState;
		const auto view = std::ranges::find(state.children, state.view, &State::Child::window);
		if (view == state.children.end() || Clock::now() - state.resized < kRest)
			return;
		const auto [width, height] = view->size;
		if (std::abs(state.size[0] - width) > 1 || std::abs(state.size[1] - height) > 1)
			Resize(width, height);
	}

	std::array<i32, 2> EditorWindow::GetPosition() const {
		if (!mState->handle)
			return {};
		const Rect rect = sDesktop->GetRect(mState->handle);
		const std::vector<long> frame = sDesktop->ReadLongs(mState->handle, "_NET_FRAME_EXTENTS", 4);
		return frame.size() == 4 ? std::array<i32, 2>{rect.left - (i32)frame[0], rect.top - (i32)frame[2]} : std::array<i32, 2>{rect.left, rect.top};
	}

	bool EditorWindow::HasFocus() {
		return std::ranges::any_of(State::sWindows, &State::focused);
	}

	void EditorWindow::Pump() {
		while (sDesktop && sDesktop->x.XPending(sDesktop->display) > 0) {
			XEvent event;
			sDesktop->x.XNextEvent(sDesktop->display, &event);
			State::Dispatch(event);
		}
		UpdateRunLoop();
	}

	void EditorWindow::Update() {
		Pump();
	}
}
