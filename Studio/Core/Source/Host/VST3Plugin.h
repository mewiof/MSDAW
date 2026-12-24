#pragma once

#include "Host/PluginFile.h"
#include "Host/PluginInstance.h"

#include <filesystem>
#include <memory>
#include <vector>

namespace daw {
	std::shared_ptr<PluginInstance> OpenVST3(const PluginRef& ref, Status& status);

	Status DescribeVST3(const std::filesystem::path& path, std::vector<PluginInfo>& out);
}
