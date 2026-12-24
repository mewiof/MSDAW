#include "Media/WaveWriter.h"

#include "Base/File.h"
#include "Base/Text.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace daw {
	static constexpr usize kHeaderSize = 44;

	static u32 GetFrameSize(WaveFormat format) {
		return format == WaveFormat::PCM16 ? 4 : format == WaveFormat::PCM24 ? 6
																			 : 8;
	}

	WaveWriter::~WaveWriter() {
		if (!mFile)
			return;
		std::fclose(mFile);
		std::error_code error;
		std::filesystem::remove(mTemporary, error);
	}

	Status WaveWriter::Open(const std::filesystem::path& path, u32 rate, WaveFormat format, bool dither) {
		mPath = path;
		mTemporary = path;
		mTemporary += ".saving";
		mRate = rate;
		mFormat = format;
		mDither = dither && format == WaveFormat::PCM16;
		mFrames = 0;
		mFile = OpenToWrite(mTemporary);
		if (!mFile)
			return Status::Error("Can't write " + PathText(path));
		WriteHeader();
		return {};
	}

	void WaveWriter::WriteHeader() {
		u8 header[kHeaderSize];
		const u32 frameSize = GetFrameSize(mFormat);
		const u32 dataSize = (u32)(mFrames * frameSize);
		const auto put = [&](usize at, u32 value, usize bytes) {
			for (usize i = 0; i < bytes; ++i)
				header[at + i] = (u8)(value >> (i * 8));
		};
		std::memcpy(header, "RIFF", 4);
		put(4, dataSize + (u32)kHeaderSize - 8, 4);
		std::memcpy(header + 8, "WAVEfmt ", 8);
		put(16, 16, 4);
		put(20, mFormat == WaveFormat::Float32 ? 3 : 1, 2);
		put(22, 2, 2);
		put(24, mRate, 4);
		put(28, mRate * frameSize, 4);
		put(32, frameSize, 2);
		put(34, frameSize * 4, 2);
		std::memcpy(header + 36, "data", 4);
		put(40, dataSize, 4);
		std::fwrite(header, 1, kHeaderSize, mFile);
	}

	f32 WaveWriter::GetNoise() {
		const auto next = [&] {
			mRandom ^= mRandom << 13;
			mRandom ^= mRandom >> 17;
			mRandom ^= mRandom << 5;
			return (f32)(mRandom >> 8) / 16777216.0f;
		};
		return next() - next();
	}

	Status WaveWriter::Write(const f32* left, const f32* right, usize frames) {
		const u32 frameSize = GetFrameSize(mFormat);
		if ((mFrames + frames) * frameSize + kHeaderSize > 0xFFFFFFF0ull)
			return Status::Error("File would be > 4 GB (WAV limit)");
		mBuffer.resize(frames * frameSize);
		u8* out = mBuffer.data();
		const auto put = [&](f32 value) {
			if (mFormat == WaveFormat::Float32) {
				std::memcpy(out, &value, 4);
				out += 4;
				return;
			}
			const bool wide = mFormat == WaveFormat::PCM24;
			const f64 full = wide ? 8388608.0 : 32768.0;
			const f64 scaled = (f64)value * full + (mDither ? GetNoise() : 0.0f);
			const i32 rounded = (i32)std::llround(std::clamp(scaled, -full, full - 1.0));
			*out++ = (u8)rounded;
			*out++ = (u8)(rounded >> 8);
			if (wide)
				*out++ = (u8)(rounded >> 16);
		};
		for (usize i = 0; i < frames; ++i) {
			put(left[i]);
			put(right[i]);
		}
		if (std::fwrite(mBuffer.data(), 1, mBuffer.size(), mFile) != mBuffer.size())
			return Status::Error("Can't write " + PathText(mPath) + " (disk may be full)");
		mFrames += frames;
		return {};
	}

	Status WaveWriter::Close() {
		std::fseek(mFile, 0, SEEK_SET);
		WriteHeader();
		const bool failed = std::ferror(mFile) != 0;
		const bool closed = std::fclose(mFile) == 0;
		mFile = nullptr;
		std::error_code error;
		if (!failed && closed)
			std::filesystem::rename(mTemporary, mPath, error);
		if (failed || !closed || error) {
			std::filesystem::remove(mTemporary, error);
			return Status::Error("Can't write " + PathText(mPath));
		}
		return {};
	}
}
