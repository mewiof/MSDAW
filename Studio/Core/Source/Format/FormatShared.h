#pragma once

#include "Edit/Draft.h"
#include "Model/Color.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace daw::format {
	inline constexpr std::string_view kProjectMark = "MSDAW project";
	inline constexpr i64 kProjectVersion = 1;

	std::string PortablePath(std::string_view path);
	std::filesystem::path FindSample(const std::filesystem::path& folder, std::string_view relative, std::string_view absolute);

	Note CleanNote(Note note);
	void SortTrack(Track& track);

	std::optional<ParamKey> FindKey(const Project& project, const ParamRef& param);

	std::string GetSaveName(const Project& project, const ParamRef& param);

	void BindParamNames(Draft& draft, std::vector<std::string>& warnings);
}
