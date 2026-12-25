#include "Host/PluginScanner.h"

#include "Base/Log.h"
#include "Base/Process.h"
#include "Base/Text.h"
#include "Base/Thread.h"
#include "Host/PluginLibrary.h"
#include "Host/ScanProcesses.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <set>

namespace daw {
	namespace {
		struct Worker {
			ScannedFile file;
			std::filesystem::path result;
			ScanProcesses::ID process = 0;
			std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
		};

		f64 GetAge(const Worker& worker) {
			return std::chrono::duration<f64>(std::chrono::steady_clock::now() - worker.started).count();
		}

		std::string TakeResult(Worker& worker) {
			std::string text;
			(void)ReadFile(worker.result, text);
			std::error_code error;
			std::filesystem::remove(worker.result, error);
			return text;
		}

		bool IsInside(const std::string& file, const std::filesystem::path& folder) {
			return MakePathKey(file).starts_with(MakePathKey(PathText(folder / "")));
		}
	}

	Status RunScanWorker(const std::filesystem::path& plugin, const std::filesystem::path& result) {
		ScanProcesses::FollowParent();
		ScannedFile file;
		file.path = PathText(plugin);
		const Status status = DescribePlugin(plugin, file.plugins);
		file.error = status.message;
		return WriteFileAtomic(result, WriteScannedFile(file));
	}

	void PluginScanner::Start(const PluginCatalog& catalog, Settings settings) {
		if (mThread.joinable())
			return;
		mCancel = false;
		mDone = false;
		mFinished = 0;
		mTotal = 0;
		mSeen.clear();
		mComplete = false;
		mThread = std::thread([this, settings = std::move(settings), known = catalog.GetFiles()] {
			Run(settings, known);
			mDone.store(true, std::memory_order_release);
		});
	}

	void PluginScanner::Cancel() {
		mCancel = true;
		if (mThread.joinable())
			mThread.join();
	}

	PluginScanner::Progress PluginScanner::GetProgress() const {
		const std::lock_guard lock(mMutex);
		return {mFinished.load(), mTotal.load(), mCurrent};
	}

	bool PluginScanner::Update(PluginCatalog& catalog) {
		const u32 before = catalog.GetRevision();
		if (mThread.joinable() && mDone.load(std::memory_order_acquire)) {
			mThread.join();
			catalog.Merge(mFound.Take());
			if (mComplete)
				catalog.Keep(mSeen);
		} else {
			catalog.Merge(mFound.Take());
		}
		return catalog.GetRevision() != before;
	}

	PluginScanner::Found PluginScanner::Search(const Settings& settings) const {
		Found found;
		std::set<std::string> seen;
		std::vector<std::filesystem::path> folders = settings.folders;
		for (usize i = 0; i < folders.size() && !mCancel; ++i) {
			const std::filesystem::path folder = folders[i];
			std::error_code error;
			std::error_code ignored;
			// links can lead back to a parent
			const std::filesystem::path real = std::filesystem::canonical(folder, error);
			if (!seen.insert(MakePathKey(PathText(error ? folder : real))).second)
				continue;
			std::filesystem::directory_iterator at(folder, error);
			for (; !error && at != std::filesystem::directory_iterator() && !mCancel; at.increment(error)) {
				const std::string extension = Lower(PathText(at->path().extension()));
				if (extension != ".vst3" && at->is_directory(ignored)) {
					folders.push_back(at->path());
				} else if (extension == ".vst3" || extension == GetPluginExtension()) {
					const std::filesystem::path file = ResolvePluginPath(at->path());
					if (std::filesystem::is_regular_file(file, ignored) && seen.insert(MakePathKey(PathText(file))).second)
						found.files.push_back(file);
				}
			}
			if (error && std::filesystem::exists(folder, ignored))
				found.unreadable.push_back(folder);
		}
		return found;
	}

	void PluginScanner::Run(const Settings& settings, const std::vector<ScannedFile>& known) {
		LowerThreadPriority();
		PluginCatalog before;
		before.Merge(known);
		std::vector<ScannedFile> queue;
		const Found found = Search(settings);
		for (const ScannedFile& file : known) {
			if (std::ranges::any_of(found.unreadable, [&](const std::filesystem::path& folder) { return IsInside(file.path, folder); }))
				mSeen.push_back(file.path);
		}
		for (const std::filesystem::path& path : found.files) {
			if (mCancel)
				return;
			ScannedFile file;
			file.path = PathText(path);
			file.stamp = GetFileStamp(path);
			const ScannedFile* old = before.Find(file.path);
			const bool skip = old && old->stamp == file.stamp && (settings.depth == Depth::Changed || (settings.depth == Depth::Failed && old->error.empty()));
			if (skip) {
				mSeen.push_back(file.path);
				continue;
			}
			switch (InspectPluginFile(path)) {
			case PluginFileKind::None:
				break;
			case PluginFileKind::WrongArchitecture:
				file.error = "32-bit plugin";
				mSeen.push_back(file.path);
				mFound.Post(std::move(file));
				break;
			default:
				mSeen.push_back(file.path);
				queue.push_back(std::move(file));
			}
		}
		mTotal = (u32)queue.size();
		if (queue.empty()) {
			mComplete = true;
			return;
		}

		ScanProcesses processes;
		std::vector<Worker> workers;
		usize next = 0;
		while (!mCancel && (next < queue.size() || !workers.empty())) {
			while (next < queue.size() && workers.size() < std::clamp<usize>(settings.processes, 1, ScanProcesses::kMost)) {
				Worker worker;
				worker.result = std::filesystem::temp_directory_path() / std::format("MSDAWScan-{}-{}.json", GetProcessNumber(), next);
				worker.file = std::move(queue[next++]);
				(void)TakeResult(worker);
				{
					const std::lock_guard lock(mMutex);
					mCurrent = worker.file.path;
				}
				std::string error;
				if (const auto process = processes.Start(settings.worker, {"--scan-worker", worker.file.path, PathText(worker.result)}, error)) {
					worker.process = *process;
					workers.push_back(std::move(worker));
					continue;
				}
				LogError("couldn't start {}: {}", PathText(settings.worker), error);
				++mFinished;
			}
			std::vector<ScanProcesses::ID> running;
			for (const Worker& worker : workers)
				running.push_back(worker.process);
			if (!running.empty())
				processes.Wait(running);
			for (usize i = 0; i < workers.size();) {
				Worker& worker = workers[i];
				const std::optional<u32> code = processes.TakeExitCode(worker.process);
				if (!code && GetAge(worker) < settings.timeoutSeconds) {
					++i;
					continue;
				}
				if (!code)
					processes.End(worker.process);
				const std::string text = TakeResult(worker);
				ScannedFile result;
				if (!code) {
					worker.file.error = std::format("didn't load within {:.0f} s", settings.timeoutSeconds);
				} else if (*code == 0 && ReadScannedFile(text, result)) {
					worker.file.plugins = std::move(result.plugins);
					worker.file.error = std::move(result.error);
				} else {
					worker.file.error = std::format("crashed on load ({})", ScanProcesses::DescribeCrash(*code));
				}
				mFound.Post(std::move(worker.file));
				workers.erase(workers.begin() + (std::ptrdiff_t)i);
				++mFinished;
			}
		}
		for (Worker& worker : workers) {
			processes.End(worker.process);
			(void)TakeResult(worker);
		}
		mComplete = !mCancel;
	}
}
