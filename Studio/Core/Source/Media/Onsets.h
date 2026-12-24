#pragma once

#include "Base/Types.h"

#include <vector>

namespace daw {
	std::vector<u32> FindOnsets(const f32* left, const f32* right, usize frames, u32 rate);
}
