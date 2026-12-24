#include "Host/CloseGuard.h"

#include "Host/Platform/Linux/X11.h"

#include <dlfcn.h>

namespace daw {
	namespace {
		// XESetWireToEvent of Xlibint.h (its macros break C++ headers)
		using Convert = int (*)(::Display* display, XEvent* event, void* wire);
		using SetConvert = Convert (*)(::Display* display, int type, Convert convert);

		SetConvert sSetConvert = nullptr;
		Convert sBefore = nullptr;
		::Display* sDisplay = nullptr;
		::Window sWindow = 0;
		Atom sProtocols = 0;
		Atom sDelete = 0;
		bool* sAsked = nullptr;

		// return False to hide the event from the engine
		int Watch(::Display* display, XEvent* event, void* wire) {
			const int converted = sBefore(display, event, wire);
			const XClientMessageEvent& message = event->xclient;
			if (!converted || !sAsked || message.window != sWindow || message.message_type != sProtocols || (Atom)message.data.l[0] != sDelete)
				return converted;
			*sAsked = true;
			return False;
		}
	}

	void CloseGuard::Hold(void* display, void* window) {
		Release();
		const X11* x = X11::Get();
		void* library = dlopen("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
		sSetConvert = library ? (SetConvert)dlsym(library, "XESetWireToEvent") : nullptr;
		if (!x || !sSetConvert || !display || !window)
			return;
		mWindow = window;
		sDisplay = (::Display*)display;
		sWindow = (::Window)window;
		sProtocols = x->XInternAtom(sDisplay, "WM_PROTOCOLS", False);
		sDelete = x->XInternAtom(sDisplay, "WM_DELETE_WINDOW", False);
		sAsked = &mAsked;
		sBefore = sSetConvert(sDisplay, ClientMessage, Watch);
	}

	void CloseGuard::Release() {
		if (!mWindow)
			return;
		sSetConvert(sDisplay, ClientMessage, sBefore);
		sAsked = nullptr;
		mWindow = nullptr;
	}
}
