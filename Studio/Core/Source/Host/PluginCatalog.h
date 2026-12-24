#pragma once

#include "Base/File.h"
#include "Host/PluginFile.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace daw {
	struct ScannedFile {
		std::string path;
		FileStamp stamp;
		std::string error;
		std::vector<PluginInfo> plugins;
	};

	std::string WriteScannedFile(const ScannedFile& file);
	Status ReadScannedFile(std::string_view text, ScannedFile& out);

	class PluginCatalog {
	public:
		Status Load(const std::filesystem::path& path);
		Status Save(const std::filesystem::path& path) const;

		const std::vector<ScannedFile>& GetFiles() const { return mFiles; }
		const std::vector<PluginInfo>& GetPlugins() const { return mPlugins; }
		const ScannedFile* Find(std::string_view path) const;
		u32 GetRevision() const { return mRevision; }

		void Merge(std::vector<ScannedFile> files);
		void Keep(const std::vector<std::string>& paths);

		std::optional<PluginRef> Locate(const PluginRef& ref) const;
	private:
		void Rebuild();

		std::vector<ScannedFile> mFiles;
		std::vector<PluginInfo> mPlugins;
		u32 mRevision = 0;
	};
}
