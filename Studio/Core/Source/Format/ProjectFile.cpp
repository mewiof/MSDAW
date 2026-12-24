#include "Format/ProjectFile.h"

#include "Base/File.h"
#include "Base/Text.h"

namespace daw {
	Status LoadProject(const std::filesystem::path& path, ProjectFile& out) {
		std::string text;
		if (Status status = ReadFile(path, text); !status)
			return status;
		std::string_view content = text;
		if (content.starts_with("\xEF\xBB\xBF"))
			content.remove_prefix(3);
		const std::filesystem::path folder = path.parent_path();
		return Trim(content.substr(0, 64)).starts_with('{') ? ReadProject(content, folder, out) : ReadLegacyProject(content, folder, out);
	}

	Status SaveProject(const std::filesystem::path& path, const Project& project, const ProjectView& view) {
		return WriteFileAtomic(path, WriteProject(project, view, path.parent_path()));
	}
}
