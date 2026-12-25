#include "TestWindow.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

static HMODULE GetModule() {
	HMODULE module = nullptr;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const wchar_t*)&GetModule, &module);
	return module;
}

void* OpenTestWindow(void* parent, int width, int height) {
	const HWND window = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, width, height, (HWND)parent, nullptr, GetModule(), nullptr);
	SetWindowPos(window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	return window;
}

void ResizeTestWindow(void* window, int width, int height) {
	SetWindowPos((HWND)window, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER);
}

void CloseTestWindow(void* window) {
	DestroyWindow((HWND)window);
}

std::string GetTestName() {
	char path[MAX_PATH] = {};
	GetModuleFileNameA(GetModule(), path, MAX_PATH);
	const std::string name = path;
	return name.substr(name.find_last_of("\\/") + 1);
}
