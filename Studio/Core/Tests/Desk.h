#pragma once

#include "Base/Types.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace daw::test {
	void RunHidden(const std::function<void()>& body);

#define HIDDEN_TEST(suite, name)                            \
	static void suite##name##Body();                        \
	TEST(suite, name) { RunHidden(&suite##name##Body); }     \
	static void suite##name##Body()

	void PumpMessages();

	void* OpenAppWindow();
	void* GetDisplay();
	void CloseAppWindow(void* window);

	void AskToClose(void* window);
	void FocusWindow(void* window);
	void HoldSpace(void* window);
	void PressSpace(void* window);
	void DragBottom(void* window, i32 pixels);
	bool IsResizable(void* window);
	bool TakesFiles(void* window);
	std::string GetWindowTitle(void* window);

	std::string RunProgram(const std::string& program, const std::vector<std::string>& arguments, const std::string& input, u32& code);

	void LinkFolder(const std::filesystem::path& link, const std::filesystem::path& target);
	void SetReadable(const std::filesystem::path& folder, bool readable);

	std::filesystem::path GetSystemLibrary();
	bool IsLibraryLoaded(const std::filesystem::path& path);
	usize MakeForeign(std::string& library);
}
