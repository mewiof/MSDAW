#include "Library/FolderWalk.h"

namespace daw {
	bool WalkFolder(const std::filesystem::path& folder, const FolderVisitor& visit) {
		std::error_code error;
		for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error)) {
			std::error_code unknown;
			const bool isFolder = std::filesystem::is_directory(entry->symlink_status(unknown));
			const Walk next = visit(*entry, isFolder);
			if (next == Walk::Stop || (next == Walk::Enter && isFolder && !WalkFolder(entry->path(), visit)))
				return false;
		}
		return true;
	}
}
