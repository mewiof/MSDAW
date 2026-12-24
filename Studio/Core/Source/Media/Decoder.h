#pragma once

#include "Base/Status.h"
#include "Media/Sample.h"

#include <filesystem>
#include <string_view>

namespace daw {
	Status DecodeSample(std::string_view data, Sample& out);
	Status LoadSample(const std::filesystem::path& path, Sample& out);
}
