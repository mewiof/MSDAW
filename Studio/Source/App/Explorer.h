#pragma once

#include <filesystem>

namespace daw {
	const char* GetExplorerName();
	void ShowInExplorer(const std::filesystem::path& path);

	std::filesystem::path GetMusicFolder();
}
