#include "Host/FileDrops.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <shellapi.h>

namespace daw {
	void AcceptFileDrops(void*, void* window) {
		DragAcceptFiles((HWND)window, TRUE);
	}
}
