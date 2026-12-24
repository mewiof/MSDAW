#include "Media/VorbisDecoder.h"

// renamed, the engine links stb_vorbis too
#define stb_vorbis_close daw_vorbis_close
#define stb_vorbis_get_comment daw_vorbis_get_comment
#define stb_vorbis_get_error daw_vorbis_get_error
#define stb_vorbis_get_file_offset daw_vorbis_get_file_offset
#define stb_vorbis_get_frame_float daw_vorbis_get_frame_float
#define stb_vorbis_get_frame_short daw_vorbis_get_frame_short
#define stb_vorbis_get_frame_short_interleaved daw_vorbis_get_frame_short_interleaved
#define stb_vorbis_get_info daw_vorbis_get_info
#define stb_vorbis_get_playback_sample_offset daw_vorbis_get_playback_sample_offset
#define stb_vorbis_get_sample_offset daw_vorbis_get_sample_offset
#define stb_vorbis_get_samples_float daw_vorbis_get_samples_float
#define stb_vorbis_get_samples_float_interleaved daw_vorbis_get_samples_float_interleaved
#define stb_vorbis_get_samples_short daw_vorbis_get_samples_short
#define stb_vorbis_get_samples_short_interleaved daw_vorbis_get_samples_short_interleaved
#define stb_vorbis_decode_memory daw_vorbis_decode_memory
#define stb_vorbis_open_memory daw_vorbis_open_memory
#define stb_vorbis_seek daw_vorbis_seek
#define stb_vorbis_seek_frame daw_vorbis_seek_frame
#define stb_vorbis_seek_start daw_vorbis_seek_start
#define stb_vorbis_stream_length_in_samples daw_vorbis_stream_length_in_samples
#define stb_vorbis_stream_length_in_seconds daw_vorbis_stream_length_in_seconds
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include <stb_vorbis.c>

namespace daw {
	bool DecodeVorbis(std::string_view data, Sample& out) {
		int error = 0;
		stb_vorbis* vorbis = stb_vorbis_open_memory((const unsigned char*)data.data(), (int)data.size(), &error, nullptr);
		if (!vorbis)
			return false;
		const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
		const bool stereo = info.channels > 1;
		out.rate = info.sample_rate;
		constexpr int kChunk = 8192;
		f32 left[kChunk];
		f32 right[kChunk];
		f32* channels[2] = {left, right};
		while (const int frames = stb_vorbis_get_samples_float(vorbis, stereo ? 2 : 1, channels, kChunk)) {
			out.left.insert(out.left.end(), left, left + frames);
			if (stereo)
				out.right.insert(out.right.end(), right, right + frames);
		}
		stb_vorbis_close(vorbis);
		return true;
	}
}
