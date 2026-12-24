#pragma once

#include "Base/Types.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace daw {
	// processes must end with the app
	class ScanProcesses {
	public:
		using ID = std::intptr_t;
		static constexpr usize kMost = 64;

		ScanProcesses();
		~ScanProcesses();
		ScanProcesses(const ScanProcesses&) = delete;
		ScanProcesses& operator=(const ScanProcesses&) = delete;

		std::optional<ID> Start(const std::filesystem::path& program, const std::vector<std::string>& arguments, std::string& error);
		void Wait(std::span<const ID> processes);
		std::optional<u32> TakeExitCode(ID process);
		void End(ID process);

		static std::string DescribeCrash(u32 code);
		static void FollowParent();
	private:
		struct State;
		std::unique_ptr<State> mState;
	};
}
