#pragma once

#include "Base/Types.h"
#include "Model/Device.h"
#include "Model/Param.h"

#include <string>
#include <string_view>
#include <vector>

namespace daw {
	struct DeviceType {
		// save format, never rename
		std::string id;
		std::string title;
		std::string description;
		std::vector<ParamSpec> params;
	};

	const std::vector<DeviceType>& GetDeviceTypes();
	const DeviceType* FindDeviceType(std::string_view id);

	Ref<Device> MakeDevice(std::string_view typeID);
	Ref<Device> MakePluginDevice(PluginRef ref);
	Ref<Chain> MakeChain(std::string name);

	std::string GetDeviceTitle(const Device& device);

	const ParamSpec* FindParam(const DeviceType& type, std::string_view id);
}
