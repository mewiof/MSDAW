#include "Base/Process.h"

#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>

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
		const auto getProgram = [](const std::string& process) {
			std::error_code error;
			return std::filesystem::read_symlink(std::format("/proc/{}/exe", process), error).filename().native();
		};
		const std::string own = getProgram("self");
		return !own.empty() && getProgram(std::to_string(number)).starts_with(own);
	}

	u64 GetProcessStart(u32 number) {
		std::ifstream file(std::format("/proc/{}/stat", number));
		std::string text;
		std::getline(file, text);
		// the program's name can have spaces, 19 fields between it + the start
		std::istringstream fields(text.substr(std::min(text.rfind(')'), text.size())));
		std::string skipped;
		for (u32 i = 0; i < 20; ++i)
			fields >> skipped;
		u64 start = 0;
		fields >> start;
		return start;
	}
}
