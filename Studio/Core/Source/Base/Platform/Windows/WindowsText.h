#pragma once

#include "Base/Text.h"

namespace daw {
	std::string ToUTF8(std::wstring_view wide);
	std::wstring ToWide(std::string_view text);
}
