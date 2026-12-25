#pragma once

#include "Edit/Draft.h"
#include "Model/Color.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace daw::format {
	inline constexpr std::string_view kProjectMark = "MSDAW project";
	inline constexpr i64 kProjectVersion = 1;

	std::string PortablePath(std::string_view path);

	// asks the disk once per file (slow on a network drive)
	class SampleFinder {
	public:
		explicit SampleFinder(std::filesystem::path folder) : mFolder(std::move(folder)) {}

		const std::string& Find(const std::string& relative, const std::string& absolute);
	private:
		std::filesystem::path Search(const std::string& relative, const std::string& absolute) const;

		std::filesystem::path mFolder;
		std::unordered_map<std::string, std::string> mFound;
	};

	inline constexpr u32 kFinestGrid = 128;

	f64 LimitTime(f64 value);
	void LimitValues(Curve& curve, const ParamSpec* spec);

	Note CleanNote(Note note);
	void SortTrack(Track& track);

	std::optional<ParamKey> FindKey(const Project& project, const ParamRef& param);

	std::string GetSaveName(const Project& project, const ParamRef& param);

	void BindParamNames(Draft& draft, std::vector<std::string>& warnings);
}
