#include "App/Explorer.h"

#include "Base/Text.h"

#include <spawn.h>
#include <sys/wait.h>

#include <cstdlib>
#include <format>
#include <fstream>

extern char** environ;

namespace daw {
	namespace {
		std::string MakeURI(const std::filesystem::path& path) {
			std::string uri = "file://";
			for (const char c : path.native()) {
				const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view("/-_.~").find(c) != std::string_view::npos;
				uri += plain ? std::string(1, c) : std::format("%{:02X}", (unsigned char)c);
			}
			return uri;
		}

		void RunShell(const char* script, const std::string& first, const std::string& second) {
			const char* words[] = {"sh", "-c", script, "sh", first.c_str(), second.c_str(), nullptr};
			pid_t process = 0;
			if (posix_spawn(&process, "/bin/sh", nullptr, nullptr, (char**)words, environ) == 0)
				waitpid(process, nullptr, 0);
		}
	}

	const char* GetExplorerName() {
		return "File Manager";
	}

	void ShowInExplorer(const std::filesystem::path& path) {
		std::error_code error;
		if (std::filesystem::is_directory(path, error)) {
			RunShell("xdg-open \"$1\" >/dev/null 2>&1 &", path.native(), {});
			return;
		}
		RunShell("(dbus-send --session --print-reply --dest=org.freedesktop.FileManager1 /org/freedesktop/FileManager1 org.freedesktop.FileManager1.ShowItems \"array:string:$1\" string: || xdg-open \"$2\") >/dev/null 2>&1 &", MakeURI(path), path.parent_path().native());
	}

	std::filesystem::path GetMusicFolder() {
		const char* home = std::getenv("HOME");
		if (!home)
			return {};
		const char* config = std::getenv("XDG_CONFIG_HOME");
		std::ifstream folders((config && *config ? std::filesystem::path(config) : std::filesystem::path(home) / ".config") / "user-dirs.dirs");
		constexpr std::string_view kName = "XDG_MUSIC_DIR=\"";
		for (std::string line; std::getline(folders, line);) {
			if (!line.starts_with(kName) || !line.ends_with('"'))
				continue;
			const std::string folder = line.substr(kName.size(), line.size() - kName.size() - 1);
			return folder.starts_with("$HOME") ? home + folder.substr(5) : folder;
		}
		return std::filesystem::path(home) / "Music";
	}
}
