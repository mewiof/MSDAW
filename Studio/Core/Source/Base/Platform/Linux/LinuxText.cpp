#include "Base/Text.h"

#include <algorithm>

namespace daw {
	std::u16string DecodeSystemText(std::string_view text) {
		static constexpr std::u16string_view kWindows1252 = u"\u20AC\uFFFD\u201A\u0192\u201E\u2026\u2020\u2021\u02C6\u2030\u0160\u2039\u0152\uFFFD\u017D\uFFFD\uFFFD\u2018\u2019\u201C\u201D\u2022\u2013\u2014\u02DC\u2122\u0161\u203A\u0153\uFFFD\u017E\u0178";
		std::u16string result;
		for (const char c : text)
			result += (u8)c >= 0x80 && (u8)c < 0xA0 ? kWindows1252[(u8)c - 0x80] : (char16_t)(u8)c;
		return result;
	}

	std::string PathText(const std::filesystem::path& path) {
		return path.native();
	}

	static bool IsWindowsPath(std::string_view text) {
		return text.starts_with("\\\\") || (text.size() > 2 && text[1] == ':' && (text[2] == '\\' || text[2] == '/'));
	}

	std::filesystem::path TextPath(std::string_view utf8) {
		std::string text(utf8);
		if (IsWindowsPath(text))
			std::ranges::replace(text, '\\', '/');
		return text;
	}

	std::string MakePathKey(std::string_view path) {
		return std::string(path);
	}
}
