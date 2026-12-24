#pragma once

#include "Base/Status.h"
#include "Base/Types.h"

#include <cstdio>
#include <filesystem>
#include <vector>

namespace daw {
	enum class WaveFormat : u8 {
		PCM16,
		PCM24,
		Float32
	};

	class WaveWriter {
	public:
		WaveWriter() = default;
		~WaveWriter();
		WaveWriter(const WaveWriter&) = delete;
		WaveWriter& operator=(const WaveWriter&) = delete;

		Status Open(const std::filesystem::path& path, u32 rate, WaveFormat format, bool dither = true);
		Status Write(const f32* left, const f32* right, usize frames);
		Status Close();

		u64 GetFrames() const { return mFrames; }
	private:
		void WriteHeader();
		f32 GetNoise();

		std::filesystem::path mPath;
		std::filesystem::path mTemporary;
		std::FILE* mFile = nullptr;
		WaveFormat mFormat = WaveFormat::PCM24;
		u32 mRate = 48000;
		bool mDither = true;
		u32 mRandom = 0x9E3779B9;
		u64 mFrames = 0;
		std::vector<u8> mBuffer;
	};
}
