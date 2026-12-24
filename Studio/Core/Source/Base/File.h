#pragma once

#include "Base/Status.h"
#include "Base/Types.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

namespace daw {
	Status ReadFile(const std::filesystem::path& path, std::string& out);

	Status WriteFileAtomic(const std::filesystem::path& path, std::string_view data);

	std::FILE* OpenToWrite(const std::filesystem::path& path);

	bool IsHidden(const std::filesystem::path& path);

	std::filesystem::path GetAppFolder();

	struct FileStamp {
		u64 size = 0;
		i64 time = 0;
		bool operator==(const FileStamp&) const = default;
	};
	FileStamp GetFileStamp(const std::filesystem::path& path);
}
