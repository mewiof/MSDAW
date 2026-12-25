#include "Media/Decoder.h"

#include "Base/File.h"
#include "Base/Text.h"
#include "Media/Onsets.h"
#include "Media/VorbisDecoder.h"

#include <algorithm>
#include <cmath>

// static, the engine links dr_libs too
#define DRWAV_API static
#define DRWAV_PRIVATE static
#define DR_WAV_NO_STDIO
#define DR_WAV_IMPLEMENTATION
#include <dr_wav.h>
#define DRFLAC_API static
#define DRFLAC_PRIVATE static
#define DR_FLAC_NO_STDIO
#define DR_FLAC_IMPLEMENTATION
#include <dr_flac.h>
#define DRMP3_API static
#define DRMP3_PRIVATE static
#define DR_MP3_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#include <dr_mp3.h>

namespace daw {
	template <typename Read>
	static void Collect(u32 channels, u64 expected, Sample& out, Read&& read) {
		constexpr usize kChunk = 16384;
		std::vector<f32> chunk(kChunk * channels);
		const usize reserved = (usize)std::min<u64>(expected, 1ull << 28);
		out.left.reserve(reserved);
		if (channels > 1)
			out.right.reserve(reserved);
		while (const usize frames = read(chunk.data(), kChunk)) {
			for (usize i = 0; i < frames; ++i)
				out.left.push_back(chunk[i * channels]);
			for (usize i = 0; channels > 1 && i < frames; ++i)
				out.right.push_back(chunk[i * channels + 1]);
		}
	}

	static bool DecodeWave(std::string_view data, Sample& out) {
		drwav wave;
		if (!drwav_init_memory(&wave, data.data(), data.size(), nullptr))
			return false;
		out.rate = wave.sampleRate;
		Collect(wave.channels, wave.totalPCMFrameCount, out, [&](f32* buffer, usize frames) { return (usize)drwav_read_pcm_frames_f32(&wave, frames, buffer); });
		drwav_uninit(&wave);
		return true;
	}

	static bool DecodeFLAC(std::string_view data, Sample& out) {
		drflac* flac = drflac_open_memory(data.data(), data.size(), nullptr);
		if (!flac)
			return false;
		out.rate = flac->sampleRate;
		Collect(flac->channels, flac->totalPCMFrameCount, out, [&](f32* buffer, usize frames) { return (usize)drflac_read_pcm_frames_f32(flac, frames, buffer); });
		drflac_close(flac);
		return true;
	}

	static bool DecodeMP3(std::string_view data, Sample& out) {
		drmp3 mp3;
		if (!drmp3_init_memory(&mp3, data.data(), data.size(), nullptr))
			return false;
		out.rate = mp3.sampleRate;
		Collect(mp3.channels, 0, out, [&](f32* buffer, usize frames) { return (usize)drmp3_read_pcm_frames_f32(&mp3, frames, buffer); });
		drmp3_uninit(&mp3);
		return true;
	}

	Status DecodeSample(std::string_view data, Sample& out) {
		out = {};
		const bool decoded = data.starts_with("OggS") ? DecodeVorbis(data, out) : DecodeWave(data, out) || DecodeFLAC(data, out) || DecodeMP3(data, out);
		if (!decoded || out.left.empty() || out.rate == 0)
			return Status::Error("unsupported sound file");
		// 1 broken sample would silence a filter for good
		for (std::vector<f32>* channel : {&out.left, &out.right})
			std::replace_if(channel->begin(), channel->end(), [](f32 sample) { return !std::isfinite(sample); }, 0.0f);
		out.peaks.Build(out.left.data(), out.right.empty() ? nullptr : out.right.data(), out.left.size());
		out.onsets = FindOnsets(out.GetLeft(), out.GetRight(), out.left.size(), out.rate);
		return {};
	}

	Status LoadSample(const std::filesystem::path& path, Sample& out) {
		std::string data;
		if (Status status = ReadFile(path, data); !status)
			return status;
		if (Status status = DecodeSample(data, out); !status)
			return Status::Error(PathText(path) + ": " + status.message);
		return {};
	}
}
