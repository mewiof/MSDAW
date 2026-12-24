#pragma once

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#undef Always
#undef Bool
#undef None
#undef Status
#undef Success

namespace daw {
#define DAW_X11_FUNCTIONS(X) \
	X(XChangeProperty) \
	X(XCreateWindow) \
	X(XDefaultRootWindow) \
	X(XDestroyWindow) \
	X(XFree) \
	X(XGetGeometry) \
	X(XGetInputFocus) \
	X(XGetWindowProperty) \
	X(XGrabKey) \
	X(XInitThreads) \
	X(XInternAtom) \
	X(XMapRaised) \
	X(XMapWindow) \
	X(XMoveWindow) \
	X(XNextEvent) \
	X(XOpenDisplay) \
	X(XPending) \
	X(XResizeWindow) \
	X(XResourceManagerString) \
	X(XSelectInput) \
	X(XSendEvent) \
	X(XSetErrorHandler) \
	X(XSetTransientForHint) \
	X(XSetWMNormalHints) \
	X(XSetWMProtocols) \
	X(XStoreName) \
	X(XSync) \
	X(XTranslateCoordinates) \
	X(XUngrabKey) \
	X(XkbKeycodeToKeysym) \
	X(XkbSetDetectableAutoRepeat)

	struct X11 {
#define DAW_X11_DECLARE(name) decltype(&::name) name = nullptr;
		DAW_X11_FUNCTIONS(DAW_X11_DECLARE)
#undef DAW_X11_DECLARE

		static const X11* Get();

		::Display* display = nullptr;
	};
}
