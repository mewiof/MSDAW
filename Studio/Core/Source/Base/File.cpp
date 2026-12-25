#include "Base/File.h"

namespace daw {
	std::filesystem::path GetTemporaryPath(const std::filesystem::path& path) {
		// not longer than the path (Windows has a limit)
		std::filesystem::path::string_type name = path.filename().native();
		if (!name.empty())
			name.back() = name.back() == '~' ? '_' : '~';
		return std::filesystem::path(path).replace_filename(name);
	}

	std::filesystem::path MakeAbsolute(const std::filesystem::path& path) {
		std::error_code error;
		const std::filesystem::path full = std::filesystem::absolute(path, error);
		return (error ? path : full).lexically_normal();
	}
}
