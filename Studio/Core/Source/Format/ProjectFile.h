#pragma once

#include "Base/Status.h"
#include "Model/Project.h"
#include "Model/View.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace daw {
	struct ProjectFile {
		Ref<Project> project;
		ProjectView view;
		// never save over it (other format)
		bool legacy = false;
		std::vector<std::string> warnings;
	};

	Status LoadProject(const std::filesystem::path& path, ProjectFile& out);
	Status SaveProject(const std::filesystem::path& path, const Project& project, const ProjectView& view);

	std::string WriteProject(const Project& project, const ProjectView& view, const std::filesystem::path& folder);
	Status ReadProject(std::string_view text, const std::filesystem::path& folder, ProjectFile& out);
	Status ReadLegacyProject(std::string_view text, const std::filesystem::path& folder, ProjectFile& out);
}
