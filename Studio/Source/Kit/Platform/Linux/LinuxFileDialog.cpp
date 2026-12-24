#include "Kit/FileDialog.h"

#include "Base/Text.h"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <format>

extern char** environ;

namespace daw {
	namespace {
		using Words = std::vector<std::string>;

		class Tool {
		public:
			Tool(bool isKDE, void* window, std::atomic<unsigned long>& helper) : mIsKDE(isKDE), mWindow(std::to_string((unsigned long)window)), mHelper(helper) {}

			std::optional<bool> PickFile(const FileDialog::Settings& settings, std::string& picked) { return Run(mIsKDE ? DescribeKDE(settings) : DescribeZenity(settings), picked); }

			bool AskToReplace(const std::filesystem::path& path) {
				const std::string question = std::format("\"{}\" exists. Replace it?", PathText(path.filename()));
				std::string text;
				return Run(mIsKDE ? Words{"kdialog", "--attach", mWindow, "--warningyesno", question} : Words{"zenity", "--question", "--no-markup", "--modal", "--attach=" + mWindow, "--text=" + question}, text).value_or(false);
			}
		private:
			static std::string GetStart(const FileDialog::Settings& settings) {
				const char* home = std::getenv("HOME");
				std::filesystem::path start = !settings.folder.empty() ? settings.folder : std::filesystem::path(home ? home : "/");
				if (settings.kind == FileDialog::Kind::Save)
					start /= TextPath(settings.name + (settings.extension.empty() ? "" : "." + settings.extension));
				else
					start /= "";
				return PathText(start);
			}

			static std::string GetPatterns(const std::string& patterns) {
				std::string all;
				for (usize at = 0; at < patterns.size();) {
					const usize end = std::min(patterns.find(';', at), patterns.size());
					const std::string pattern = patterns.substr(at, end - at);
					at = end + 1;
					std::string upper = pattern;
					std::ranges::transform(upper, upper.begin(), [](char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; });
					all += (all.empty() ? "" : " ") + (pattern == "*.*" ? "*" : pattern + " " + upper);
				}
				return all;
			}

			Words DescribeZenity(const FileDialog::Settings& settings) const {
				// zenity 4 opens the parent of an existing folder
				const std::string start = GetStart(settings) + (settings.kind == FileDialog::Kind::Open ? "*" : "");
				Words words = {"zenity", "--file-selection", "--modal", "--attach=" + mWindow, "--title=" + settings.title, "--filename=" + start};
				if (settings.kind == FileDialog::Kind::Save)
					words.insert(words.end(), {"--save", "--confirm-overwrite"});
				if (settings.kind == FileDialog::Kind::Folder)
					words.push_back("--directory");
				for (const FileDialog::Filter& filter : settings.filters)
					words.push_back(std::format("--file-filter={} | {}", filter.name, GetPatterns(filter.pattern)));
				return words;
			}

			Words DescribeKDE(const FileDialog::Settings& settings) const {
				const char* kind = settings.kind == FileDialog::Kind::Save ? "--getsavefilename" : settings.kind == FileDialog::Kind::Folder ? "--getexistingdirectory" : "--getopenfilename";
				Words words = {"kdialog", "--attach", mWindow, "--title", settings.title, kind, GetStart(settings)};
				std::string filters;
				for (const FileDialog::Filter& filter : settings.filters)
					filters += std::format("{}{} ({})", filters.empty() ? "" : "\n", filter.name, GetPatterns(filter.pattern));
				if (!filters.empty())
					words.push_back(filters);
				return words;
			}

			std::optional<bool> Run(const Words& words, std::string& text) {
				std::vector<char*> arguments;
				for (const std::string& word : words)
					arguments.push_back((char*)word.c_str());
				arguments.push_back(nullptr);
				int out[2] = {};
				if (pipe2(out, O_CLOEXEC) != 0)
					return std::nullopt;
				posix_spawn_file_actions_t files;
				posix_spawn_file_actions_init(&files);
				posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
				posix_spawn_file_actions_adddup2(&files, out[1], STDOUT_FILENO);
				pid_t process = 0;
				const int failed = posix_spawnp(&process, arguments[0], &files, nullptr, arguments.data(), environ);
				posix_spawn_file_actions_destroy(&files);
				close(out[1]);
				if (failed == 0)
					mHelper = (unsigned long)process;
				char buffer[4096];
				for (ssize_t count = 0; failed == 0 && (count = read(out[0], buffer, sizeof(buffer))) > 0;)
					text.append(buffer, (usize)count);
				close(out[0]);
				if (failed != 0)
					return std::nullopt;
				mHelper = 0;
				int status = 0;
				waitpid(process, &status, 0);
				if (text.ends_with('\n'))
					text.pop_back();
				return WIFEXITED(status) && WEXITSTATUS(status) == 0;
			}

			bool mIsKDE;
			std::string mWindow;
			std::atomic<unsigned long>& mHelper;
		};
	}

	Status FileDialog::Show(void* window, const Settings& settings, std::atomic<unsigned long>& helper, std::optional<std::filesystem::path>& picked) {
		const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
		const bool prefersKDE = desktop && ContainsNoCase(desktop, "KDE");
		for (const bool isKDE : {prefersKDE, !prefersKDE}) {
			Tool tool(isKDE, window, helper);
			std::string text;
			const std::optional<bool> chosen = tool.PickFile(settings, text);
			if (!chosen)
				continue;
			if (!*chosen || text.empty())
				return {};
			std::filesystem::path path = TextPath(text);
			if (settings.kind == Kind::Save && !settings.extension.empty() && !EqualsNoCase(PathText(path.extension()), "." + settings.extension)) {
				path += "." + settings.extension;
				std::error_code error;
				if (std::filesystem::exists(path, error) && !tool.AskToReplace(path))
					return {};
			}
			picked = path;
			return {};
		}
		return Status::Error("file dialogs need zenity/kdialog. Install one of them");
	}

	void FileDialog::Dismiss(unsigned long helper) {
		if (helper != 0)
			kill((pid_t)helper, SIGTERM);
	}
}
