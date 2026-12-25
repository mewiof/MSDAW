#pragma once

#include "Model/Project.h"

#include <optional>

namespace daw::edits {
	const ParamSpec* FindSpec(const OwnerPlace& owner, ParamKey key);
	std::optional<f64> GetParam(const Project& project, const OwnerPlace& owner, ParamKey key);

	bool CanAutomate(const OwnerPlace& owner, ParamKey key);
	bool CanMap(const Device& rack, const OwnerPlace& target, ParamKey key);
	bool CanModulate(const Device& modulator, const OwnerPlace& target, ParamKey key);
}
