#pragma once

#include "Base/Types.h"

#include <string>

namespace daw {
	std::string GetPitchName(u32 pitch);
	bool IsWhiteKey(u32 pitch);
	std::string DescribeFrequency(f64 hertz);
}
