#include "Host/ScanProcesses.h"

#include "Base/Text.h"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <format>
#include <thread>

extern char** environ;

namespace daw {
	struct ScanProcesses::State {};

	ScanProcesses::ScanProcesses() = default;

	ScanProcesses::~ScanProcesses() = default;

	std::optional<ScanProcesses::ID> ScanProcesses::Start(const std::filesystem::path& program, const std::vector<std::string>& arguments, std::string& error) {
		std::vector<char*> words = {(char*)program.c_str()};
		for (const std::string& argument : arguments)
			words.push_back((char*)argument.c_str());
		words.push_back(nullptr);

		posix_spawn_file_actions_t files;
		posix_spawn_file_actions_init(&files);
		posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
		posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
		posix_spawn_file_actions_addopen(&files, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
		posix_spawnattr_t attributes;
		posix_spawnattr_init(&attributes);
		posix_spawnattr_setpgroup(&attributes, 0);
		posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
		pid_t process = 0;
		const int failed = posix_spawn(&process, program.c_str(), &files, &attributes, words.data(), environ);
		posix_spawnattr_destroy(&attributes);
		posix_spawn_file_actions_destroy(&files);
		if (failed == 0)
			return process;
		error = std::strerror(failed);
		return std::nullopt;
	}

	void ScanProcesses::Wait(std::span<const ID>) {
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}

	std::optional<u32> ScanProcesses::TakeExitCode(ID process) {
		siginfo_t ended = {};
		if (waitid(P_PID, (id_t)process, &ended, WEXITED | WNOHANG | WNOWAIT) == 0 && ended.si_pid == 0)
			return std::nullopt;
		// kill before waitpid (PID may be reused after)
		kill((pid_t)-process, SIGKILL);
		int status = 0;
		waitpid((pid_t)process, &status, 0);
		return WIFSIGNALED(status) ? 128u + (u32)WTERMSIG(status) : (u32)WEXITSTATUS(status);
	}

	void ScanProcesses::End(ID process) {
		kill((pid_t)-process, SIGKILL);
		waitpid((pid_t)process, nullptr, 0);
	}

	std::string ScanProcesses::DescribeCrash(u32 code) {
		return code > 128 ? strsignal((int)code - 128) : std::format("exit code {}", code);
	}

	void ScanProcesses::FollowParent() {
		prctl(PR_SET_PDEATHSIG, SIGKILL);
	}
}
