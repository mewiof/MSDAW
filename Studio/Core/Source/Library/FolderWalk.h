#pragma once

#include "Base/Types.h"

#include <filesystem>
#include <functional>

namespace daw {
	enum class Walk : u8 {
		Enter,
		Skip,
		Stop
	};
	using FolderVisitor = std::function<Walk(const std::filesystem::directory_entry& entry, bool isFolder)>;

	// without unreadable folders/links. false if stopped
	bool WalkFolder(const std::filesystem::path& folder, const FolderVisitor& visit);
}
