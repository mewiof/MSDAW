#include "Kit/FileDialog.h"

#include <chrono>
#include <utility>

namespace daw {
	FileDialog::~FileDialog() {
		if (!mThread.joinable())
			return;
		while (!mDone) {
			Dismiss(mHelper);
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		mThread.join();
	}

	void FileDialog::Open(void* window, Settings settings, std::function<void(const std::filesystem::path&)> onPick) {
		if (IsOpen())
			return;
		mDone = false;
		mHelper = 0;
		mPicked = std::nullopt;
		mOnPick = std::move(onPick);
		mThread = std::thread([this, window, settings = std::move(settings)] {
			mStatus = Show(window, settings, mHelper, mPicked);
			mDone = true;
		});
	}

	Status FileDialog::Update() {
		if (!mDone || !mThread.joinable())
			return {};
		mThread.join();
		const std::function<void(const std::filesystem::path&)> pick = std::exchange(mOnPick, {});
		if (mPicked)
			pick(*std::exchange(mPicked, std::nullopt));
		return mStatus;
	}
}
