#include "Host/PluginFile.h"

#include "Base/Text.h"
#include "Host/PluginLibrary.h"
#include "Host/VST2Plugin.h"
#include "Host/VST3Plugin.h"

namespace daw {
	PluginFileKind InspectPluginFile(const std::filesystem::path& path) {
		const std::optional<LibraryFile> file = ReadLibraryFile(ResolvePluginPath(path));
		if (!file)
			return PluginFileKind::None;
		PluginFileKind kind = PluginFileKind::None;
		if (file->exports.contains("GetPluginFactory"))
			kind = PluginFileKind::VST3;
		else if (file->exports.contains("VSTPluginMain") || file->exports.contains("main"))
			kind = PluginFileKind::VST2;
		return kind != PluginFileKind::None && !file->native ? PluginFileKind::WrongArchitecture : kind;
	}

	std::filesystem::path ResolvePluginPath(const std::filesystem::path& path) {
		std::error_code error;
		if (!std::filesystem::is_directory(path, error))
			return path;
		const std::filesystem::path folder = path / "Contents" / GetBundleFolder();
		std::filesystem::path file = folder / path.filename();
		if (std::filesystem::exists(file.replace_extension(GetBundleExtension()), error))
			return file;
		for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
			if (EqualsNoCase(PathText(entry.path().extension()), GetBundleExtension()))
				return entry.path();
		}
		return path;
	}

	Status DescribePlugin(const std::filesystem::path& path, std::vector<PluginInfo>& out) {
		const std::filesystem::path file = ResolvePluginPath(path);
		switch (InspectPluginFile(file)) {
		case PluginFileKind::VST2:
			return DescribeVST2(file, out);
		case PluginFileKind::VST3:
			return DescribeVST3(file, out);
		case PluginFileKind::WrongArchitecture:
			return Status::Error("not a 64-bit plugin for this processor");
		default:
			return Status::Error("not a plugin");
		}
	}
}
