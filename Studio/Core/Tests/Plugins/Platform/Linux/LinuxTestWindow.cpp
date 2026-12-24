#include "TestWindow.h"

#include "Host/Platform/Linux/X11.h"

#include <dlfcn.h>

using daw::X11;

void* OpenTestWindow(void* parent, int width, int height) {
	const X11* x = X11::Get();
	if (!x)
		return nullptr;
	const ::Window window = x->XCreateWindow(x->display, (::Window)parent, 0, 0, (unsigned)width, (unsigned)height, 0, CopyFromParent, InputOutput, nullptr, 0, nullptr);
	x->XMapWindow(x->display, window);
	x->XSync(x->display, False);
	return (void*)window;
}

void ResizeTestWindow(void* window, int width, int height) {
	const X11* x = X11::Get();
	if (!x || !window)
		return;
	x->XResizeWindow(x->display, (::Window)window, (unsigned)width, (unsigned)height);
	x->XSync(x->display, False);
}

void CloseTestWindow(void* window) {
	const X11* x = X11::Get();
	if (!x || !window)
		return;
	x->XDestroyWindow(x->display, (::Window)window);
	x->XSync(x->display, False);
}

std::string GetTestName() {
	Dl_info info = {};
	dladdr((void*)&GetTestName, &info);
	const std::string name = info.dli_fname;
	return name.substr(name.find_last_of('/') + 1);
}
