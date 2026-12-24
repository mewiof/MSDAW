#pragma once

#include "Base/Status.h"
#include "Base/Types.h"

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace daw {
	std::string_view GetPluginExtension();
	std::string_view GetBundleExtension();
	std::string_view GetBundleFolder();
	std::vector<std::string> GetPluginFolders();

	struct LibraryFile {
		bool native = false;
		std::set<std::string> exports;
	};
	std::optional<LibraryFile> ReadLibraryFile(const std::filesystem::path& path);

	// never unloaded, many plugins crash on unload
	void* OpenLibrary(const std::filesystem::path& path, Status& status);
	void* FindFunction(void* library, const char* name);
	bool EnterVST3(void* library);
}
