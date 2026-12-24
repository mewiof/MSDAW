#pragma once

#include "Base/Types.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace daw {
	void AppendUTF8(std::string& out, u32 code);
	std::string ToUTF8(std::u16string_view text);
	std::u16string ToUTF16(std::string_view text);

	// legacy projects may have text in the system code page
	std::u16string DecodeSystemText(std::string_view text);
	std::string CleanText(std::string_view text);

	std::string PathText(const std::filesystem::path& path);
	std::filesystem::path TextPath(std::string_view utf8);
	std::string MakePathKey(std::string_view path);

	std::string Lower(std::string_view text);
	bool EqualsNoCase(std::string_view a, std::string_view b);
	bool ContainsNoCase(std::string_view text, std::string_view part);
	std::string_view Trim(std::string_view text);

	std::vector<std::string> SplitWords(std::string_view text);
	bool HasWords(std::string_view text, const std::vector<std::string>& words);

	std::vector<std::string> WrapLines(std::string_view text, usize columns);

	std::string EncodeBase64(const std::vector<u8>& bytes);
	bool DecodeBase64(std::string_view text, std::vector<u8>& out);

	template <typename Taken>
	std::string UniqueName(const std::string& base, Taken&& taken) {
		if (!taken(base))
			return base;
		for (u32 number = 2;; ++number) {
			std::string name = base + " " + std::to_string(number);
			if (!taken(name))
				return name;
		}
	}
}
