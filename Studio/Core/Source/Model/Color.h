#pragma once

#include "Base/Types.h"

#include <string>
#include <string_view>

namespace daw {
	struct Color {
		u8 red = 0;
		u8 green = 0;
		u8 blue = 0;
		u8 alpha = 0;

		static constexpr Color RGB(u8 red, u8 green, u8 blue) { return {red, green, blue, 255}; }
		explicit operator bool() const { return alpha != 0; }
		bool operator==(const Color&) const = default;
	};

	std::string GetColorText(Color color);
	Color ParseColor(std::string_view text);
}
