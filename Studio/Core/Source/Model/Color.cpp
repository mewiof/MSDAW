#include "Model/Color.h"

#include <charconv>
#include <format>

namespace daw {
	std::string GetColorText(Color color) {
		return std::format("#{:02X}{:02X}{:02X}", color.red, color.green, color.blue);
	}

	Color ParseColor(std::string_view text) {
		u32 value = 0;
		if (text.size() != 7 || text[0] != '#' || std::from_chars(text.data() + 1, text.data() + 7, value, 16).ptr != text.data() + 7)
			return {};
		return Color::RGB((u8)(value >> 16), (u8)(value >> 8), (u8)value);
	}
}
