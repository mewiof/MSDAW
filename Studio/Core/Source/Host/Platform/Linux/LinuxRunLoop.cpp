#include "Host/Platform/Linux/LinuxRunLoop.h"

#include "Host/VST3Support.h"
#include "pluginterfaces/gui/iplugview.h"

#include <poll.h>

#include <algorithm>
#include <chrono>

namespace daw {
	namespace {
		namespace sdk = Steinberg;
		using Clock = std::chrono::steady_clock;

		class RunLoop final : public sdk::U::ImplementsNonDestroyable<sdk::U::Directly<sdk::Linux::IRunLoop>> {
		public:
			sdk::tresult PLUGIN_API registerEventHandler(sdk::Linux::IEventHandler* handler, sdk::Linux::FileDescriptor file) override {
				if (!handler || std::ranges::any_of(mFiles, [&](const File& known) { return known.handler.get() == handler && known.file == file; }))
					return sdk::kInvalidArgument;
				mFiles.push_back({handler, file});
				return sdk::kResultOk;
			}
			sdk::tresult PLUGIN_API unregisterEventHandler(sdk::Linux::IEventHandler* handler) override {
				return std::erase_if(mFiles, [&](const File& known) { return known.handler.get() == handler; }) > 0 ? sdk::kResultOk : sdk::kInvalidArgument;
			}
			sdk::tresult PLUGIN_API registerTimer(sdk::Linux::ITimerHandler* handler, sdk::Linux::TimerInterval milliseconds) override {
				if (!handler || milliseconds == 0)
					return sdk::kInvalidArgument;
				const std::chrono::milliseconds interval(milliseconds);
				mTimers.push_back({handler, interval, Clock::now() + interval});
				return sdk::kResultOk;
			}
			sdk::tresult PLUGIN_API unregisterTimer(sdk::Linux::ITimerHandler* handler) override {
				return std::erase_if(mTimers, [&](const Timer& known) { return known.handler.get() == handler; }) > 0 ? sdk::kResultOk : sdk::kInvalidArgument;
			}

			void Update() {
				UpdateFiles();
				UpdateTimers();
			}
		private:
			struct File {
				sdk::IPtr<sdk::Linux::IEventHandler> handler;
				int file = 0;
				bool operator==(const File& other) const { return handler.get() == other.handler.get() && file == other.file; }
			};
			struct Timer {
				sdk::IPtr<sdk::Linux::ITimerHandler> handler;
				std::chrono::milliseconds interval;
				Clock::time_point next;
			};

			void UpdateFiles() {
				const std::vector<File> files = mFiles;
				std::vector<pollfd> waits;
				for (const File& file : files)
					waits.push_back({file.file, POLLIN, 0});
				if (waits.empty() || poll(waits.data(), (nfds_t)waits.size(), 0) <= 0)
					return;
				for (usize i = 0; i < files.size(); ++i) {
					if (waits[i].revents != 0 && std::ranges::find(mFiles, files[i]) != mFiles.end())
						files[i].handler->onFDIsSet(files[i].file);
				}
			}

			void UpdateTimers() {
				const Clock::time_point now = Clock::now();
				std::vector<sdk::IPtr<sdk::Linux::ITimerHandler>> due;
				for (Timer& timer : mTimers) {
					if (timer.next > now)
						continue;
					timer.next = std::max(timer.next + timer.interval, now);
					due.push_back(timer.handler);
				}
				for (const auto& handler : due) {
					if (std::ranges::any_of(mTimers, [&](const Timer& timer) { return timer.handler.get() == handler.get(); }))
						handler->onTimer();
				}
			}

			std::vector<File> mFiles;
			std::vector<Timer> mTimers;
		};

		// leaked, plugins use it until exit
		RunLoop& GetRunLoop() {
			static auto* sLoop = new RunLoop();
			return *sLoop;
		}
	}

	void UpdateRunLoop() {
		GetRunLoop().Update();
	}

	bool vst3::FindRunLoop(const sdk::TUID id, void** object) {
		return sdk::FUnknownPrivate::iidEqual(id, sdk::Linux::IRunLoop::iid) && GetRunLoop().queryInterface(id, object) == sdk::kResultOk;
	}
}
