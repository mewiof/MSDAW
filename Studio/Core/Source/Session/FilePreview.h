#pragma once

#include "Base/Background.h"
#include "Engine/AudioEngine.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace daw {
	class FilePreview {
	public:
		FilePreview(Background& background, AudioEngine& engine) : mBackground(background), mEngine(engine) {}

		void Play(const std::filesystem::path& file);
		void Stop();
		void Update();

		const std::filesystem::path& GetFile() const { return mFile; }
		std::string TakeError() { return std::exchange(mError, {}); }
	private:
		Background& mBackground;
		AudioEngine& mEngine;
		std::filesystem::path mFile;
		bool mLoading = false;
		std::shared_ptr<std::atomic<u32>> mNewest = std::make_shared<std::atomic<u32>>(0);
		std::string mError;
	};
}
