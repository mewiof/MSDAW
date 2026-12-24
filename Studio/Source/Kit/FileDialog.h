#pragma once

#include "Base/Status.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace daw {
	class FileDialog {
	public:
		enum class Kind {
			Open,
			Save,
			Folder
		};
		struct Filter {
			std::string name;
			std::string pattern;
		};
		struct Settings {
			Kind kind = Kind::Open;
			std::string title = {};
			std::vector<Filter> filters = {};
			std::filesystem::path folder = {};
			std::string name = {};
			std::string extension = {};
		};

		FileDialog() = default;
		~FileDialog();
		FileDialog(const FileDialog&) = delete;
		FileDialog& operator=(const FileDialog&) = delete;

		void Open(void* window, Settings settings, std::function<void(const std::filesystem::path&)> onPick);
		bool IsOpen() const { return mThread.joinable(); }
		Status Update();
	private:
		// helper = id of the thread/process with the window
		static Status Show(void* window, const Settings& settings, std::atomic<unsigned long>& helper, std::optional<std::filesystem::path>& picked);
		static void Dismiss(unsigned long helper);

		std::thread mThread;
		std::atomic<unsigned long> mHelper{0};
		std::atomic<bool> mDone{false};
		Status mStatus;
		std::optional<std::filesystem::path> mPicked;
		std::function<void(const std::filesystem::path&)> mOnPick;
	};
}
