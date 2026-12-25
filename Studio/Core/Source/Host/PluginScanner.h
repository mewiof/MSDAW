#pragma once

#include "Base/Queue.h"
#include "Host/PluginCatalog.h"

#include <atomic>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace daw {
	class PluginScanner {
	public:
		enum class Depth : u8 {
			Changed,
			Failed,
			Everything
		};
		struct Settings {
			std::vector<std::filesystem::path> folders;
			std::filesystem::path worker;
			Depth depth = Depth::Changed;
			f64 timeoutSeconds = 30.0;
			u32 processes = 4;
		};
		struct Progress {
			u32 done = 0;
			u32 total = 0;
			std::string current;
		};

		PluginScanner() = default;
		~PluginScanner() { Cancel(); }
		PluginScanner(const PluginScanner&) = delete;
		PluginScanner& operator=(const PluginScanner&) = delete;

		void Start(const PluginCatalog& catalog, Settings settings);
		void Cancel();
		bool IsRunning() const { return mThread.joinable(); }
		Progress GetProgress() const;

		bool Update(PluginCatalog& catalog);
	private:
		void Run(const Settings& settings, const std::vector<ScannedFile>& known);
		struct Found {
			std::vector<std::filesystem::path> files;
			std::vector<std::filesystem::path> unreadable;
		};
		Found Search(const Settings& settings) const;

		std::thread mThread;
		std::atomic<bool> mCancel{false};
		std::atomic<bool> mDone{false};
		std::atomic<u32> mFinished{0};
		std::atomic<u32> mTotal{0};
		mutable std::mutex mMutex;
		std::string mCurrent;
		Mailbox<ScannedFile> mFound;
		std::vector<std::string> mSeen;
		bool mComplete = false;
	};

	Status RunScanWorker(const std::filesystem::path& plugin, const std::filesystem::path& result);
}
