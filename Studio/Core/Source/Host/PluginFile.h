#pragma once

#include "Base/Status.h"
#include "Base/Types.h"
#include "Model/Device.h"

#include <filesystem>
#include <string>
#include <vector>

namespace daw {
	struct PluginInfo {
		PluginRef ref;
		std::string vendor;
		std::string version;
		std::string category;
	};

	enum class PluginFileKind : u8 {
		None,
		VST2,
		VST3,
		WrongArchitecture
	};
	PluginFileKind InspectPluginFile(const std::filesystem::path& path);

	std::filesystem::path ResolvePluginPath(const std::filesystem::path& path);

	Status DescribePlugin(const std::filesystem::path& path, std::vector<PluginInfo>& out);
}
