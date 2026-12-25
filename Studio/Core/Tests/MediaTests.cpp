#include "Base/File.h"
#include "Base/Text.h"
#include "Media/Decoder.h"
#include "Media/SampleStore.h"
#include "Media/WaveWriter.h"
#include "Session/FilePreview.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>

namespace daw::test {
	class Media : public testing::Test {
	protected:
		void SetUp() override {
			std::filesystem::remove_all(mFolder);
			std::filesystem::create_directories(mFolder);
		}
		void TearDown() override { std::filesystem::remove_all(mFolder); }

		void WriteTone(const std::string& name, WaveFormat format, usize frames, bool dither = false) {
			std::vector<f32> left(frames);
			std::vector<f32> right(frames);
			for (usize i = 0; i < frames; ++i) {
				left[i] = std::sin((f32)i * 0.05f) * 0.8f;
				right[i] = (f32)i / frames - 0.5f;
			}
			WaveWriter writer;
			ASSERT_TRUE(writer.Open(mFolder / name, 44100, format, dither));
			ASSERT_TRUE(writer.Write(left.data(), right.data(), frames / 2));
			ASSERT_TRUE(writer.Write(left.data() + frames / 2, right.data() + frames / 2, frames - frames / 2));
			ASSERT_TRUE(writer.Close());
		}

		std::filesystem::path mFolder = std::filesystem::temp_directory_path() / "msdaw-media-test";
	};

	TEST_F(Media, WaveFormatsRoundTrip) {
		const std::pair<WaveFormat, f64> formats[] = {{WaveFormat::PCM16, 1.0 / 32768}, {WaveFormat::PCM24, 1.0 / 8388608}, {WaveFormat::Float32, 0.0}};
		for (const auto& [format, step] : formats) {
			WriteTone("tone.wav", format, 1001);
			Sample sample;
			const Status status = LoadSample(mFolder / "tone.wav", sample);
			ASSERT_TRUE(status) << status.message;
			ASSERT_EQ(sample.GetFrames(), 1001u);
			EXPECT_EQ(sample.rate, 44100u);
			for (usize i = 0; i < 1001; ++i) {
				ASSERT_NEAR(sample.left[i], std::sin((f32)i * 0.05f) * 0.8f, step * 0.51 + 1e-9);
				ASSERT_NEAR(sample.right[i], (f32)i / 1001 - 0.5f, step * 0.51 + 1e-9);
			}
		}
	}

	TEST_F(Media, FormatsDecodeSameTone) {
		for (const char* name : {"tone.aiff", "tone.flac", "tone.ogg", "tone.mp3"}) {
			Sample sample;
			const Status status = LoadSample(std::filesystem::path(MSDAW_TEST_DATA) / name, sample);
			ASSERT_TRUE(status) << status.message;
			EXPECT_EQ(sample.rate, 44100u) << name;
			ASSERT_TRUE(sample.IsStereo()) << name;
			EXPECT_NEAR((f64)sample.GetFrames(), 8820.0, 2400.0) << name;
			f64 energy[2] = {};
			for (usize i = 4000; i < 6000; ++i) {
				energy[0] += sample.left[i] * sample.left[i] / 2000.0;
				energy[1] += sample.right[i] * sample.right[i] / 2000.0;
			}
			EXPECT_NEAR(std::sqrt(energy[0] * 2.0), 0.5, 0.02) << name;
			EXPECT_NEAR(std::sqrt(energy[1] * 2.0), 0.25, 0.02) << name;
			EXPECT_NEAR(sample.left[5000], sample.left[5100], 0.03) << name;
			EXPECT_NEAR(sample.right[5000], sample.right[5050], 0.03) << name;
		}
	}

	TEST_F(Media, DitherStaysBelowOneStep) {
		WriteTone("tone.wav", WaveFormat::PCM16, 20000, true);
		Sample sample;
		ASSERT_TRUE(LoadSample(mFolder / "tone.wav", sample));
		f64 sum = 0.0;
		f64 largest = 0.0;
		for (usize i = 0; i < 20000; ++i) {
			const f64 error = (sample.right[i] - ((f64)i / 20000 - 0.5)) * 32768.0;
			sum += error;
			largest = std::max(largest, std::abs(error));
		}
		EXPECT_NEAR(sum / 20000, 0.0, 0.02);
		EXPECT_LE(largest, 1.51);
		EXPECT_GT(largest, 0.6);
	}

	TEST_F(Media, LoudSamplesClip) {
		const f32 loud[] = {3.0f, -3.0f};
		WaveWriter writer;
		ASSERT_TRUE(writer.Open(mFolder / "loud.wav", 48000, WaveFormat::PCM16, false));
		ASSERT_TRUE(writer.Write(loud, loud, 2));
		ASSERT_TRUE(writer.Close());
		Sample sample;
		ASSERT_TRUE(LoadSample(mFolder / "loud.wav", sample));
		EXPECT_NEAR(sample.left[0], 1.0f, 1e-4f);
		EXPECT_EQ(sample.left[1], -1.0f);
	}

	TEST_F(Media, BrokenSamplesBecomeSilent) {
		constexpr f32 kInfinity = std::numeric_limits<f32>::infinity();
		const f32 left[] = {0.5f, std::numeric_limits<f32>::quiet_NaN(), 0.25f};
		const f32 right[] = {kInfinity, -kInfinity, -0.25f};
		WaveWriter writer;
		ASSERT_TRUE(writer.Open(mFolder / "broken.wav", 48000, WaveFormat::Float32, false));
		ASSERT_TRUE(writer.Write(left, right, 3));
		ASSERT_TRUE(writer.Close());
		Sample sample;
		ASSERT_TRUE(LoadSample(mFolder / "broken.wav", sample));
		EXPECT_EQ(sample.left, (std::vector<f32>{0.5f, 0.0f, 0.25f}));
		EXPECT_EQ(sample.right, (std::vector<f32>{0.0f, 0.0f, -0.25f}));
	}

	TEST_F(Media, UnfinishedFileIsDeleted) {
		{
			WaveWriter writer;
			ASSERT_TRUE(writer.Open(mFolder / "cut.wav", 48000, WaveFormat::PCM24));
			EXPECT_FALSE(std::filesystem::exists(mFolder / "cut.wav"));
		}
		EXPECT_TRUE(std::filesystem::is_empty(mFolder));
		WaveWriter writer;
		EXPECT_FALSE(writer.Open(mFolder / "no such folder" / "x.wav", 48000, WaveFormat::PCM24));
	}

	TEST_F(Media, RejectsGarbage) {
		Sample sample;
		EXPECT_FALSE(DecodeSample("", sample));
		EXPECT_FALSE(DecodeSample(std::string(5000, 'x'), sample));
		EXPECT_FALSE(DecodeSample("OggS but not really", sample));
		EXPECT_FALSE(DecodeSample("RIFF\x10\x00\x00\x00WAVEfmt ", sample));
		EXPECT_FALSE(LoadSample(mFolder / "missing.wav", sample));
	}

	TEST_F(Media, PeaksMatchAtAllZooms) {
		std::vector<f32> samples(100000);
		for (usize i = 0; i < samples.size(); ++i)
			samples[i] = std::sin((f32)i * 0.01f) * 0.5f;
		samples[54321] = 1.0f;
		samples[77777] = -1.0f;
		PeakPyramid peaks;
		peaks.Build(samples.data(), nullptr, samples.size());
		for (const f64 width : {1.0, 10.0, 200.0, 5000.0, 60000.0}) {
			const Peak high = peaks.Get(0, samples.data(), 54321.0 - width * 0.5, 54322.0 + width * 0.5);
			EXPECT_EQ(high.high, 1.0f) << width;
			EXPECT_EQ(peaks.Get(1, samples.data(), 77777.0, 77778.0 + width).low, -1.0f) << width;
		}
		EXPECT_EQ(peaks.Get(0, samples.data(), 200000.0, 200100.0).high, 0.0f);
		const Peak all = peaks.Get(0, samples.data(), -50.0, 1e9);
		EXPECT_EQ(all.high, 1.0f);
		EXPECT_EQ(all.low, -1.0f);
	}

	TEST_F(Media, ReloadsChangedFiles) {
		Background background;
		SampleStore store(background);
		WriteTone("tone.wav", WaveFormat::PCM16, 1000);
		const std::string path = PathText(mFolder / "tone.wav");
		EXPECT_EQ(store.Request(path).state, SampleStore::State::Loading);
		EXPECT_EQ(store.Request(PathText(mFolder / "later.wav")).state, SampleStore::State::Loading);
		background.Drain();
		const Ref<Sample> first = store.Request(path).sample;
		ASSERT_NE(first, nullptr);
		EXPECT_EQ(store.GetRevision(), 2u);
		EXPECT_EQ(store.Request(PathText(mFolder / "later.wav")).state, SampleStore::State::Missing);
		store.Refresh();
		background.Drain();
		EXPECT_EQ(store.Request(path).sample, first);

		WriteTone("tone.wav", WaveFormat::PCM16, 2000);
		WriteTone("later.wav", WaveFormat::PCM16, 500);
		store.Refresh();
		EXPECT_EQ(store.Request(path).sample, first);
		background.Drain();
		EXPECT_EQ(store.Request(path).sample->GetFrames(), 2000u);
		EXPECT_EQ(store.Request(PathText(mFolder / "later.wav")).state, SampleStore::State::Ready);
		store.Trim({path});
		EXPECT_EQ(store.Load(PathText(mFolder / "later.wav")).sample->GetFrames(), 500u);
	}

	TEST_F(Media, LoadReadsCurrentFile) {
		Background background;
		SampleStore store(background);
		const std::string path = PathText(mFolder / "tone.wav");
		EXPECT_EQ(store.Load(path).state, SampleStore::State::Missing);
		WriteTone("tone.wav", WaveFormat::PCM16, 1000);
		const Ref<Sample> first = store.Load(path).sample;
		ASSERT_NE(first, nullptr);
		EXPECT_EQ(store.Load(path).sample, first);
		WriteTone("tone.wav", WaveFormat::PCM16, 2000);
		EXPECT_EQ(store.Load(path).sample->GetFrames(), 2000u);

		WriteTone("tone.wav", WaveFormat::PCM16, 3000);
		store.Refresh(path);
		EXPECT_TRUE(store.IsLoading(path));
		EXPECT_EQ(store.Request(path).sample->GetFrames(), 2000u);
		background.Drain();
		EXPECT_FALSE(store.IsLoading(path));
		EXPECT_EQ(store.Request(path).sample->GetFrames(), 3000u);
		store.Refresh(path);
		EXPECT_FALSE(store.IsLoading(path));
	}

	TEST_F(Media, OnlyNewestPreviewIsDecoded) {
		WriteTone("tone.wav", WaveFormat::PCM24, 20 * 44100);
		Background background(1);
		AudioEngine engine({}, 0);
		FilePreview preview(background, engine);
		const auto measure = [&](u32 count) {
			std::mutex gate;
			std::unique_lock closed(gate);
			background.Run([&] { const std::lock_guard lock(gate); });
			for (u32 i = 0; i < count; ++i)
				preview.Play(mFolder / "tone.wav");
			const auto start = std::chrono::steady_clock::now();
			closed.unlock();
			background.Drain();
			EXPECT_NE(engine.GetPreview().GetSample(), nullptr);
			return std::chrono::steady_clock::now() - start;
		};
		const auto one = std::min({measure(1), measure(1), measure(1)});
		EXPECT_LT(measure(40), one * 15);
	}
}
