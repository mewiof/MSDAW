#include "Base/File.h"

namespace daw {
	std::filesystem::path GetTemporaryPath(const std::filesystem::path& path) {
		// not longer than the path (Windows has a limit)
		std::filesystem::path::string_type name = path.filename().native();
		if (!name.empty())
			name.back() = name.back() == '~' ? '_' : '~';
		return std::filesystem::path(path).replace_filename(name);
	}
}
