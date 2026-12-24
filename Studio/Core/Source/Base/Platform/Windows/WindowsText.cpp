#include "Base/Platform/Windows/WindowsText.h"

#include <algorithm>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace daw {
	std::string ToUTF8(std::wstring_view wide) {
		return ToUTF8(std::u16string(wide.begin(), wide.end()));
	}

	std::wstring ToWide(std::string_view text) {
		const std::u16string wide = ToUTF16(text);
		return {wide.begin(), wide.end()};
	}

	std::u16string DecodeSystemText(std::string_view text) {
		std::wstring wide((usize)MultiByteToWideChar(CP_ACP, 0, text.data(), (int)text.size(), nullptr, 0), L'\0');
		MultiByteToWideChar(CP_ACP, 0, text.data(), (int)text.size(), wide.data(), (int)wide.size());
		return {wide.begin(), wide.end()};
	}

	std::string PathText(const std::filesystem::path& path) {
		return ToUTF8(path.native());
	}

	std::filesystem::path TextPath(std::string_view utf8) {
		return std::filesystem::path(ToWide(utf8));
	}

	std::string MakePathKey(std::string_view path) {
		std::string key = Lower(path);
		std::ranges::replace(key, '\\', '/');
		return key;
	}
}
