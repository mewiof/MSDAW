#include "Host/FileDrops.h"

#include "Host/Platform/Linux/X11.h"

namespace daw {
	void AcceptFileDrops(void* display, void* window) {
		const X11* x = X11::Get();
		if (!x)
			return;
		const Atom version = 5;
		const Atom aware = x->XInternAtom((::Display*)display, "XdndAware", False);
		x->XChangeProperty((::Display*)display, (::Window)window, aware, XA_ATOM, 32, PropModeReplace, (const unsigned char*)&version, 1);
	}
}
