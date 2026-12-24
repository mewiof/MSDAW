#include "Host/Platform/Linux/X11.h"

#include <dlfcn.h>

namespace daw {
	static XErrorHandler sOther = nullptr;
	static ::Display* sDisplay = nullptr;

	// default handler exits the app when a plugin window is gone (damn Xlib)
	static int OnError(::Display* display, XErrorEvent* event) {
		return sOther && display != sDisplay ? sOther(display, event) : 0;
	}

	const X11* X11::Get() {
		static X11 sX11;
		static const bool sLoaded = [] {
			void* library = dlopen("libX11.so.6", RTLD_LAZY | RTLD_GLOBAL);
			if (!library)
				return false;
			bool complete = true;
#define DAW_X11_LOAD(name) complete &= (sX11.name = (decltype(sX11.name))dlsym(library, #name)) != nullptr;
			DAW_X11_FUNCTIONS(DAW_X11_LOAD)
#undef DAW_X11_LOAD
			if (!complete)
				return false;
			sX11.XInitThreads();
			return true;
		}();
		if (!sLoaded)
			return nullptr;
		if (!sX11.display) {
			sX11.display = sX11.XOpenDisplay(nullptr);
			if (!sX11.display)
				return nullptr;
			sDisplay = sX11.display;
			const XErrorHandler before = sX11.XSetErrorHandler(nullptr);
			const XErrorHandler usual = sX11.XSetErrorHandler(OnError);
			sOther = before != usual ? before : nullptr;
			sX11.XkbSetDetectableAutoRepeat(sX11.display, True, nullptr);
		}
		return &sX11;
	}
}
