#pragma once

#include "Host/PluginInstance.h"
#include "Host/PluginFile.h"

#include <filesystem>
#include <memory>
#include <vector>

namespace daw {
	std::shared_ptr<PluginInstance> OpenVST2(const PluginRef& ref, f64 sampleRate, Status& status);

	Status DescribeVST2(const std::filesystem::path& path, std::vector<PluginInfo>& out);
}
