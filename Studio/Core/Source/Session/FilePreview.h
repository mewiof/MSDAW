#pragma once

#include "Base/Background.h"
#include "Engine/AudioEngine.h"

#include <filesystem>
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
		u32 mNumber = 0;
		std::string mError;
	};
}
