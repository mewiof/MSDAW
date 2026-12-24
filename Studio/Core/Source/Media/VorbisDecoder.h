#pragma once

#include "Media/Sample.h"

#include <string_view>

namespace daw {
	bool DecodeVorbis(std::string_view data, Sample& out);
}
