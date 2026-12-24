#pragma once

#include "Edit/Draft.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace daw {
	struct PluginParamName {
		ParamKey key = 0;
		std::string name;
	};

	bool BindPluginParams(Draft& draft, DeviceID device, const std::vector<PluginParamName>& params);

	using PluginNameLookup = std::function<const std::vector<PluginParamName>*(DeviceID)>;

	std::optional<ParamRef> FindParamByName(const Track& track, const std::string& name, const PluginNameLookup& lookup);

	void ResolveCurves(Draft& draft, TrackID track, const PluginNameLookup& lookup);
}
