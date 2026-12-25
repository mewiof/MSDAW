#include "DSP/FFT.h"
#include "DSP/Stretch.h"
#include "Media/Onsets.h"
#include "Rig.h"

namespace daw::test {
	using dsp::StretchSettings;

	namespace {
		struct Line : dsp::SourceMap {
			f64 speed = 1.0;
			f64 offset = 0.0;
			f64 GetPosition(f64 frame) const override { return offset + frame * speed; }
			f64 GetFrame(f64 position) const override { return (position - offset) / speed; }
		};

		constexpr StretchSettings::Method kMethods[] = {StretchSettings::Method::Aligned, StretchSettings::Method::Scattered, StretchSettings::Method::Spectral};
	}

	static StretchSettings MakeSettings(StretchSettings::Method method, f64 pitch = 1.0) {
		StretchSettings settings;
		settings.method = method;
		settings.readStep = pitch;
		settings.pitchRatio = pitch;
		if (method == StretchSettings::Method::Scattered)
			settings.reach = 0.0;
		return settings;
	}

	static Stereo RunStretch(const Stereo& in, const StretchSettings& settings, const Line& map, usize frames, std::span<const u32> onsets = {}, bool reversed = false, f64 lead = 0.0) {
		const auto kernel = dsp::SincKernel::Get(settings.readStep);
		const dsp::StretchSource source = {in.left.data(), in.right.data(), in.GetFrames(), reversed, kernel.get(), onsets};
		dsp::Stretcher stretcher;
		stretcher.SetLead(lead);
		Stereo out(frames);
		for (usize at = 0, size = 256; at < frames; at += size, size = size == 256 ? 100 : 256) {
			size = std::min(size, frames - at);
			stretcher.Render(source, settings, map, (i64)at, (u32)size, out.left.data() + at, out.right.data() + at);
		}
		return out;
	}

	static f64 GetTone(const std::vector<f32>& samples, usize from, usize count, f64 hertz) {
		f64 real = 0.0;
		f64 imaginary = 0.0;
		for (usize i = 0; i < count; ++i) {
			const f64 window = 1.0 - std::cos(dsp::kTau * (f64)i / (f64)count);
			real += samples[from + i] * window * std::cos(dsp::kTau * hertz * (f64)i / 48000.0);
			imaginary += samples[from + i] * window * std::sin(dsp::kTau * hertz * (f64)i / 48000.0);
		}
		return std::hypot(real, imaginary) * 2.0 / (f64)count;
	}

	static Stereo MakeHits(usize frames) {
		dsp::Random random(1);
		return MakeSignal(frames, [&](usize i) {
			const f64 t = (f64)(i % 12000) / 48000.0;
			return (random.Next() * 2.0 - 1.0) * std::exp(-t * 60.0) * 0.6 + std::sin(dsp::kTau * 60.0 * t) * std::exp(-t * 12.0) * 0.4;
		});
	}

	TEST(FFT, FindsTone) {
		for (const usize size : {8, 64, 128, 4096}) {
			dsp::FFT fft(size);
			std::vector<f32> real(size);
			std::vector<f32> imaginary(size);
			for (usize i = 0; i < size; ++i) {
				real[i] = (f32)std::cos(dsp::kTau * 3.0 * (f64)i / (f64)size);
				imaginary[i] = (f32)std::sin(dsp::kTau * 3.0 * (f64)i / (f64)size);
			}
			const std::vector<f32> before = real;
			fft.Forward(real.data(), imaginary.data());
			for (usize bin = 0; bin < size; ++bin)
				ASSERT_NEAR(real[bin] / (f64)size, bin == 3 ? 1.0 : 0.0, 1e-5) << size << " " << bin;
			fft.Inverse(real.data(), imaginary.data());
			for (usize i = 0; i < size; ++i)
				ASSERT_NEAR(real[i] / (f64)size, before[i], 1e-5);
		}
	}

	TEST(Sinc, ReadsBetweenSamples) {
		const Stereo in = MakeSine(10000, 3000.0, 0.5);
		const auto kernel = dsp::SincKernel::Get(1.0);
		std::vector<f32> left(500);
		std::vector<f32> right(500);
		kernel->Read(in.left.data(), in.right.data(), in.GetFrames(), 1000.37, 0.61, left.data(), right.data(), 500);
		for (usize i = 0; i < 500; ++i)
			ASSERT_NEAR(left[i], 0.5 * std::sin(dsp::kTau * 3000.0 * (1000.37 + 0.61 * (f64)i) / 48000.0), 2e-5) << i;
		EXPECT_EQ(left, right);
	}

	TEST(Sinc, FastReadsDontAlias) {
		const Stereo in = MakeSine(48000, 15000.0, 0.5);
		std::vector<f32> left(4000);
		std::vector<f32> right(4000);
		dsp::SincKernel::Get(3.0)->Read(in.left.data(), in.right.data(), in.GetFrames(), 10000.0, 3.0, left.data(), right.data(), 4000);
		EXPECT_LT(GetPeak(left), 0.0005);
	}

	TEST(Sinc, SilentOutsideFile) {
		const Stereo in = MakeSignal(1000, [](usize) { return 1.0; });
		std::vector<f32> left(300);
		std::vector<f32> right(300);
		dsp::SincKernel::Get(1.0)->Read(in.left.data(), in.right.data(), in.GetFrames(), -200.0, 1.0, left.data(), right.data(), 300);
		EXPECT_EQ(left[50], 0.0f);
		EXPECT_NEAR(left[299], 1.0f, 0.02f);
		dsp::SincKernel::Get(1.0)->Read(in.left.data(), in.right.data(), in.GetFrames(), 5000.0, -1.0, left.data(), right.data(), 300);
		EXPECT_EQ(GetPeak(left), 0.0);
	}

	TEST(Stretch, UnstretchedIsUnchanged) {
		const Stereo in = MakeHits(60000);
		const std::vector<u32> onsets = FindOnsets(in.left.data(), in.right.data(), in.GetFrames(), 48000);
		Line map;
		map.offset = 5000.0;
		for (const auto method : kMethods) {
			const Stereo out = RunStretch(in, MakeSettings(method), map, 40000, onsets);
			for (usize i = 0; i < out.GetFrames(); ++i)
				ASSERT_NEAR(out.left[i], in.left[i + 5000], 2e-5) << (int)method << " " << i;
		}
	}

	TEST(Stretch, LengthAndPitchAreIndependent) {
		const Stereo in = MakeSine(48000 * 6, 440.0, 0.5);
		for (const auto method : {StretchSettings::Method::Aligned, StretchSettings::Method::Spectral}) {
			for (const auto& [speed, pitch] : std::initializer_list<std::pair<f64, f64>>{{0.7, 1.0}, {1.6, 1.0}, {1.0, 1.5}, {0.8, 0.75}}) {
				Line map;
				map.speed = speed;
				const Stereo out = RunStretch(in, MakeSettings(method, pitch), map, 96000);
				EXPECT_NEAR(GetTone(out.left, 24000, 48000, 440.0 * pitch), 0.5, 0.005) << (int)method << " " << speed << " " << pitch;
				EXPECT_NEAR(GetLevel(out.left, 24000), 0.5, 0.005) << (int)method << " " << speed << " " << pitch;
			}
		}
	}

	TEST(Stretch, ScatteredGrainsHaveNoGaps) {
		const Stereo in = MakeSine(48000 * 6, 440.0, 0.5);
		StretchSettings settings = MakeSettings(StretchSettings::Method::Scattered);
		settings.overlap = 2;
		settings.reach = 500.0;
		Line map;
		map.speed = 0.75;
		EXPECT_GT(GetLevel(RunStretch(in, settings, map, 96000).left, 24000), 0.2);
	}

	TEST(Stretch, ShortSlicesHaveNoGaps) {
		const Stereo in = MakeSine(48000 * 4, 440.0, 0.5);
		std::vector<u32> onsets;
		for (u32 at = 100; at < 48000 * 4; at += 5000)
			onsets.push_back(at);
		for (const auto method : kMethods) {
			for (const f64 pitch : {1.0, 2.0}) {
				StretchSettings settings = MakeSettings(method, pitch);
				settings.grainFrames = 8000.0;
				Line map;
				map.speed = 0.7;
				const Stereo out = RunStretch(in, settings, map, 48000 * 3, onsets);
				f64 lowest = 1.0;
				for (usize at = 24000; at + 240 < out.GetFrames(); at += 240)
					lowest = std::min(lowest, GetPeak({out.left.begin() + at, out.left.begin() + at + 240}));
				EXPECT_GT(lowest, 0.05) << (int)method << " " << pitch;
			}
		}
	}

	TEST(Stretch, LeadDoesntChangeSamples) {
		const Stereo in = MakeHits(48000 * 3);
		const std::vector<u32> onsets = FindOnsets(in.left.data(), in.right.data(), in.GetFrames(), 48000);
		for (const auto method : kMethods) {
			StretchSettings settings = MakeSettings(method, 1.3);
			settings.grainFrames = 20000.0;
			settings.overlap = 2;
			Line map;
			map.speed = 0.8;
			const Stereo late = RunStretch(in, settings, map, 96000, onsets);
			const Stereo early = RunStretch(in, settings, map, 96000, onsets, false, 0.99);
			EXPECT_GT(GetPeak(late.left), 0.1) << (int)method;
			EXPECT_EQ(late.left, early.left) << (int)method;
			EXPECT_EQ(late.right, early.right) << (int)method;
		}
	}

	TEST(Stretch, KeepsStereoImage) {
		for (const f64 angle : {0.25, 0.5}) {
			Stereo in = MakeSine(48000 * 4, 300.0, 0.5);
			for (usize i = 0; i < in.GetFrames(); ++i)
				in.right[i] = (f32)(0.5 * std::sin(dsp::kTau * (300.0 * (f64)i / 48000.0 + angle)));
			Line map;
			map.speed = 0.8;
			for (const auto method : {StretchSettings::Method::Aligned, StretchSettings::Method::Spectral}) {
				const Stereo out = RunStretch(in, MakeSettings(method), map, 96000);
				f64 cross = 0.0;
				for (usize i = 48000; i < 96000; ++i)
					cross += out.left[i] * out.right[i] / 48000.0;
				EXPECT_NEAR(cross, 0.125 * std::cos(dsp::kTau * angle), 0.005) << (int)method << " " << angle;
				EXPECT_NEAR(GetLevel(out.right, 48000), 0.5, 0.01) << (int)method << " " << angle;
			}
		}
	}

	TEST(Stretch, HitsPlayOnceOnTime) {
		const Stereo in = MakeHits(48000 * 6);
		const std::vector<u32> onsets = FindOnsets(in.left.data(), in.right.data(), in.GetFrames(), 48000);
		for (const auto method : {StretchSettings::Method::Aligned, StretchSettings::Method::Spectral}) {
			for (const f64 speed : {0.6, 0.9, 1.4}) {
				StretchSettings settings = MakeSettings(method);
				settings.drift = 4800.0;
				Line map;
				map.speed = speed;
				const Stereo out = RunStretch(in, settings, map, 48000 * 3, onsets);
				u32 count = 0;
				for (f64 due = 12000.0 / speed; due < 48000.0 * 2.8; due += 12000.0 / speed) {
					const usize at = (usize)std::llround(due);
					const usize source = 12000 * (usize)std::llround(due * speed / 12000.0);
					f64 error = 1e9;
					f64 energy = 0.0;
					for (usize late = 0; late < 5; ++late) {
						f64 sum = 0.0;
						energy = 0.0;
						for (usize i = 0; i < 480; ++i) {
							const f64 expected = in.left[source + i];
							sum += (out.left[at + i + late - 2] - expected) * (out.left[at + i + late - 2] - expected);
							energy += expected * expected;
						}
						error = std::min(error, sum);
					}
					EXPECT_LT(error, energy * 0.06) << (int)method << " " << speed << " " << at;
					f64 before = 0.0;
					for (usize i = 150; i < 480; ++i)
						before += out.left[at - i] * out.left[at - i];
					EXPECT_LT(before, energy * 0.12) << (int)method << " " << speed << " " << at;
					++count;
				}
				EXPECT_GT(count, 5u);
			}
		}
	}

	TEST(Stretch, ReversedReadsFromEnd) {
		const Stereo in = MakeSignal(20000, [](usize i) { return (f64)i / 20000.0; });
		const Stereo out = RunStretch(in, MakeSettings(StretchSettings::Method::Aligned), Line{}, 10000, {}, true);
		for (usize i = 100; i < 9000; i += 100)
			ASSERT_NEAR(out.left[i], (19999.0 - (f64)i) / 20000.0, 0.001) << i;
	}

	TEST(Stretch, PreservesFormants) {
		const Stereo in = MakeSignal(48000 * 3, [](usize i) {
			f64 sum = 0.0;
			for (u32 harmonic = 1; harmonic <= 40; ++harmonic) {
				const f64 hertz = 150.0 * harmonic;
				sum += 0.1 * std::exp(-std::pow((hertz - 1200.0) / 400.0, 2.0)) * std::sin(dsp::kTau * hertz * (f64)i / 48000.0 + harmonic);
			}
			return sum;
		});
		const auto findPeak = [](const Stereo& out, f64 base) {
			f64 best = 0.0;
			f64 loudest = 0.0;
			for (f64 hertz = base; hertz < 5000.0; hertz += base) {
				const f64 level = GetTone(out.left, 24000, 48000, hertz);
				if (level > loudest) {
					loudest = level;
					best = hertz;
				}
			}
			return best;
		};
		StretchSettings settings = MakeSettings(StretchSettings::Method::Spectral, 1.6);
		EXPECT_NEAR(findPeak(RunStretch(in, settings, Line{}, 96000), 240.0), 1920.0, 1.0);
		settings.formants = 1.0;
		EXPECT_NEAR(findPeak(RunStretch(in, settings, Line{}, 96000), 240.0), 1200.0, 241.0);
	}

	TEST(Onsets, FindsOnsetsWithinMillisecond) {
		const Stereo in = MakeHits(48000 * 3);
		const std::vector<u32> onsets = FindOnsets(in.left.data(), in.right.data(), in.GetFrames(), 48000);
		ASSERT_EQ(onsets.size(), 12u);
		for (usize i = 1; i < onsets.size(); ++i)
			EXPECT_NEAR(onsets[i], 12000.0 * (f64)i, 48.0);
	}

	TEST(Onsets, SteadyTonesHaveNoLaterOnsets) {
		const Stereo sine = MakeSine(48000 * 2, 200.0, 0.5);
		const std::vector<u32> steady = FindOnsets(sine.left.data(), sine.right.data(), sine.GetFrames(), 48000);
		EXPECT_TRUE(steady.empty() || steady.back() < 512);
		const Stereo chord = MakeSignal(48000 * 2, [](usize i) {
			f64 sum = 0.0;
			for (const f64 hertz : {110.0, 220.5, 331.0, 880.0, 3000.0})
				sum += std::sin(dsp::kTau * hertz * (f64)i / 48000.0);
			return sum * 0.1 * (f64)i / 96000.0;
		});
		const std::vector<u32> swelling = FindOnsets(chord.left.data(), chord.right.data(), chord.GetFrames(), 48000);
		EXPECT_TRUE(swelling.empty() || swelling.back() < 2000) << swelling.back();
		EXPECT_TRUE(FindOnsets(nullptr, nullptr, 0, 48000).empty());
	}
}
