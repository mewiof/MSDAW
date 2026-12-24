#include "Base/Process.h"

#include <unistd.h>

#include <filesystem>
#include <format>
#include <fstream>

namespace daw {
	std::vector<std::string> GetProcessArguments() {
		std::vector<std::string> arguments;
		std::ifstream words("/proc/self/cmdline");
		for (std::string word; std::getline(words, word, '\0');)
			arguments.push_back(word);
		if (!arguments.empty())
			arguments.erase(arguments.begin());
		return arguments;
	}

	u32 GetProcessNumber() {
		return (u32)getpid();
	}

	bool IsProcessRunning(u32 number) {
		// PIDs get reused, compare programs
		const auto getProgram = [](const std::string& process) {
			std::error_code error;
			return std::filesystem::read_symlink(std::format("/proc/{}/exe", process), error).filename().native();
		};
		const std::string own = getProgram("self");
		return !own.empty() && getProgram(std::to_string(number)).starts_with(own);
	}
}
