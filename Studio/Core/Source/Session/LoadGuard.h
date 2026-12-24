#pragma once

#include "Base/Status.h"

#include <filesystem>
#include <string>
#include <vector>

namespace daw {
	class LoadGuard {
	public:
		explicit LoadGuard(std::filesystem::path folder);

		Status Begin(const std::string& plugin);
		void End();

		void Trust(const std::string& plugin);
	private:
		std::filesystem::path GetMark() const;
		std::filesystem::path GetList() const { return mFolder / "Suspects.txt"; }
		void SaveList() const;

		std::filesystem::path mFolder;
		std::vector<std::string> mSuspects;
	};
}
