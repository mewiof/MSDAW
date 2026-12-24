#pragma once

#include "Base/Types.h"

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace daw {
	struct MovedFile {
		std::string from;
		std::filesystem::path to;
	};

	std::vector<MovedFile> FindMovedFiles(const std::filesystem::path& folder, const std::vector<std::string>& missing, const std::atomic<bool>* cancel = nullptr);

	std::vector<MovedFile> FollowMovedFile(const MovedFile& known, const std::vector<std::string>& missing);
}
