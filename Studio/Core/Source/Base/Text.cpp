#include "Base/Text.h"

#include <algorithm>
#include <array>

namespace daw {
	void AppendUTF8(std::string& out, u32 code) {
		if (code < 0x80) {
			out += (char)code;
		} else if (code < 0x800) {
			out += (char)(0xC0 | code >> 6);
			out += (char)(0x80 | (code & 63));
		} else if (code < 0x10000) {
			out += (char)(0xE0 | code >> 12);
			out += (char)(0x80 | (code >> 6 & 63));
			out += (char)(0x80 | (code & 63));
		} else {
			out += (char)(0xF0 | code >> 18);
			out += (char)(0x80 | (code >> 12 & 63));
			out += (char)(0x80 | (code >> 6 & 63));
			out += (char)(0x80 | (code & 63));
		}
	}

	std::string ToUTF8(std::u16string_view text) {
		std::string result;
		result.reserve(text.size());
		for (usize i = 0; i < text.size(); ++i) {
			u32 code = text[i];
			if (code >= 0xD800 && code < 0xE000) {
				const bool pair = code < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000;
				code = pair ? 0x10000 + ((code - 0xD800) << 10) + (text[++i] - 0xDC00) : 0xFFFD;
			}
			AppendUTF8(result, code);
		}
		return result;
	}

	static bool DecodeUTF8(std::string_view text, std::u16string& out) {
		static constexpr u32 kSmallest[] = {0, 0, 0x80, 0x800, 0x10000};
		for (usize i = 0; i < text.size();) {
			const u8 first = (u8)text[i];
			const usize size = first < 0x80 ? 1 : first < 0xC0 ? 0 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : first < 0xF8 ? 4 : 0;
			if (size == 0 || text.size() - i < size)
				return false;
			u32 code = size == 1 ? first : first & (0x7Fu >> size);
			for (usize at = i + 1; at < i + size; ++at) {
				if (((u8)text[at] & 0xC0) != 0x80)
					return false;
				code = code << 6 | ((u8)text[at] & 0x3F);
			}
			if (code < kSmallest[size] || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000))
				return false;
			if (code >= 0x10000) {
				out += (char16_t)(0xD800 + ((code - 0x10000) >> 10));
				out += (char16_t)(0xDC00 + ((code - 0x10000) & 0x3FF));
			} else {
				out += (char16_t)code;
			}
			i += size;
		}
		return true;
	}

	std::u16string ToUTF16(std::string_view text) {
		std::u16string result;
		result.reserve(text.size());
		return DecodeUTF8(text, result) ? result : DecodeSystemText(text);
	}

	std::string CleanText(std::string_view text) {
		return ToUTF8(ToUTF16(text));
	}

	static char LowerChar(char c) {
		return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
	}

	std::string Lower(std::string_view text) {
		std::string result(text);
		std::transform(result.begin(), result.end(), result.begin(), LowerChar);
		return result;
	}

	bool EqualsNoCase(std::string_view a, std::string_view b) {
		return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return LowerChar(x) == LowerChar(y); });
	}

	bool ContainsNoCase(std::string_view text, std::string_view part) {
		return std::search(text.begin(), text.end(), part.begin(), part.end(), [](char x, char y) { return LowerChar(x) == LowerChar(y); }) != text.end() || part.empty();
	}

	std::vector<std::string> SplitWords(std::string_view text) {
		std::vector<std::string> words;
		const std::string folded = Lower(text);
		for (usize at = 0; at < folded.size();) {
			const usize end = std::min(folded.find_first_of(" \t", at), folded.size());
			if (end > at)
				words.push_back(folded.substr(at, end - at));
			at = end + 1;
		}
		return words;
	}

	bool HasWords(std::string_view text, const std::vector<std::string>& words) {
		return std::ranges::all_of(words, [&](const std::string& word) { return text.find(word) != std::string_view::npos; });
	}

	std::string_view Trim(std::string_view text) {
		const usize first = text.find_first_not_of(" \t\r\n");
		if (first == std::string_view::npos)
			return {};
		return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
	}

	static constexpr std::string_view kBase64Digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

	std::vector<std::string> WrapLines(std::string_view text, usize columns) {
		std::vector<std::string> lines;
		while (!text.empty()) {
			const usize end = std::min(text.find('\n'), text.size());
			std::string_view line = text.substr(0, end);
			text.remove_prefix(std::min(end + 1, text.size()));
			if (line.ends_with('\r'))
				line.remove_suffix(1);
			while (line.size() > columns) {
				const usize space = line.rfind(' ', columns);
				usize cut = space == std::string_view::npos || space == 0 ? columns : space;
				while (cut > 1 && ((u8)line[cut] & 0xC0) == 0x80)
					--cut;
				lines.emplace_back(line.substr(0, cut));
				line.remove_prefix(cut);
				line = Trim(line);
			}
			lines.emplace_back(line);
		}
		return lines;
	}

	std::string EncodeBase64(const std::vector<u8>& bytes) {
		std::string text;
		text.reserve((bytes.size() + 2) / 3 * 4);
		for (usize i = 0; i < bytes.size(); i += 3) {
			const usize left = std::min<usize>(3, bytes.size() - i);
			const u32 group = (u32)bytes[i] << 16 | (left > 1 ? (u32)bytes[i + 1] << 8 : 0) | (left > 2 ? (u32)bytes[i + 2] : 0);
			text += kBase64Digits[group >> 18];
			text += kBase64Digits[group >> 12 & 63];
			text += left > 1 ? kBase64Digits[group >> 6 & 63] : '=';
			text += left > 2 ? kBase64Digits[group & 63] : '=';
		}
		return text;
	}

	bool DecodeBase64(std::string_view text, std::vector<u8>& out) {
		static const std::array<i8, 256> values = [] {
			std::array<i8, 256> table;
			table.fill(-1);
			for (usize i = 0; i < kBase64Digits.size(); ++i)
				table[(u8)kBase64Digits[i]] = (i8)i;
			return table;
		}();
		out.clear();
		out.reserve(text.size() / 4 * 3);
		u32 group = 0;
		u32 bits = 0;
		bool ended = false;
		for (const char c : text) {
			if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
				continue;
			if (c == '=') {
				ended = true;
				continue;
			}
			const i8 value = values[(u8)c];
			if (value < 0 || ended)
				return false;
			group = group << 6 | (u32)value;
			bits += 6;
			if (bits >= 8) {
				bits -= 8;
				out.push_back((u8)(group >> bits & 0xFF));
			}
		}
		return true;
	}
}
