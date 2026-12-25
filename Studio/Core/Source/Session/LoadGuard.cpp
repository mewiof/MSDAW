#include "Session/LoadGuard.h"

#include "Base/File.h"
#include "Base/Log.h"
#include "Base/Process.h"
#include "Base/Text.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <sstream>

namespace daw {
	namespace {
		constexpr std::string_view kMark = "Loading ";

		// no flush (only has to survive a crash of the app)
		void Write(const std::filesystem::path& path, const std::string& text) {
			if (std::FILE* file = OpenToWrite(path)) {
				std::fwrite(text.data(), 1, text.size(), file);
				std::fclose(file);
			}
		}
	}

	LoadGuard::LoadGuard(std::filesystem::path folder) : mFolder(std::move(folder)) {
		std::string text;
		if (ReadFile(GetList(), text)) {
			std::istringstream lines(text);
			for (std::string line; std::getline(lines, line);) {
				if (!line.empty())
					mSuspects.push_back(line);
			}
		}
		const usize known = mSuspects.size();
		std::error_code error;
		std::vector<std::filesystem::path> marks;
		for (const auto& entry : std::filesystem::directory_iterator(mFolder, error)) {
			const std::string name = PathText(entry.path().stem());
			u32 process = 0;
			if (name.starts_with(kMark) && std::from_chars(name.data() + kMark.size(), name.data() + name.size(), process).ec == std::errc() && !IsProcessRunning(process))
				marks.push_back(entry.path());
		}
		for (const std::filesystem::path& mark : marks) {
			std::string plugin;
			if (ReadFile(mark, plugin) && !plugin.empty() && std::ranges::find(mSuspects, plugin) == mSuspects.end()) {
				LogWarning("the app crashed while loading {}", plugin);
				mSuspects.push_back(std::move(plugin));
			}
			std::filesystem::remove(mark, error);
		}
		if (mSuspects.size() != known)
			SaveList();
	}

	std::filesystem::path LoadGuard::GetMark() const {
		return mFolder / std::format("{}{}.txt", kMark, GetProcessNumber());
	}

	void LoadGuard::SaveList() const {
		std::string text;
		for (const std::string& plugin : mSuspects)
			text += plugin + "\n";
		Write(GetList(), text);
	}

	Status LoadGuard::Begin(const std::string& plugin) {
		if (std::ranges::find(mSuspects, plugin) != mSuspects.end())
			return Status::Error("the app crashed on the last load of this plugin");
		Write(GetMark(), plugin);
		return {};
	}

	void LoadGuard::End() {
		std::error_code error;
		std::filesystem::remove(GetMark(), error);
	}

	void LoadGuard::Trust(const std::string& plugin) {
		if (std::erase(mSuspects, plugin) > 0)
			SaveList();
	}
}
