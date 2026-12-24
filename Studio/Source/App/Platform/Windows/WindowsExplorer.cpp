#include "App/Explorer.h"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>

namespace daw {
	const char* GetExplorerName() {
		return "Explorer";
	}

	void ShowInExplorer(const std::filesystem::path& path) {
		std::error_code error;
		if (std::filesystem::is_directory(path, error)) {
			ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			return;
		}
		const std::wstring arguments = L"/select,\"" + path.native() + L"\"";
		ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
	}

	std::filesystem::path GetMusicFolder() {
		wchar_t* text = nullptr;
		std::filesystem::path folder;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Music, 0, nullptr, &text)))
			folder = text;
		CoTaskMemFree(text);
		return folder;
	}
}
