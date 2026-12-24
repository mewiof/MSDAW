#include "Media/Onsets.h"

#include "DSP/FFT.h"
#include "DSP/Math.h"

#include <algorithm>
#include <array>

namespace daw {
	namespace {
		constexpr usize kSize = 512;
		constexpr usize kHop = 128;
		constexpr usize kBands = 9;
		constexpr f32 kFullRiseDb = 20.0f;
		constexpr f32 kThreshold = 0.22f;
		constexpr f32 kFloorDb = -66.0f;
		constexpr f64 kDistanceMs = 35.0;
	}

	namespace {
		using Bands = std::array<f32, kBands>;
	}

	static std::vector<Bands> GetBandLevels(const f32* left, const f32* right, usize frames) {
		dsp::FFT fft(kSize);
		std::vector<f32> window(kSize);
		for (usize i = 0; i < kSize; ++i)
			window[i] = (f32)(0.5 - 0.5 * std::cos(dsp::kTau * (f64)i / kSize));
		std::array<usize, kBands + 1> edges;
		for (usize band = 0; band <= kBands; ++band)
			edges[band] = (usize)std::lround(std::pow((f64)(kSize / 2), (f64)(band + 1) / (kBands + 1)));
		std::vector<Bands> levels((frames - kSize / 2) / kHop + 2, Bands{});
		std::vector<f32> real(kSize);
		std::vector<f32> imaginary(kSize);
		f32 loudest = 1e-9f;
		for (usize hop = 1; hop < levels.size(); ++hop) {
			for (usize i = 0; i < kSize; ++i) {
				const i64 at = (i64)((hop - 1) * kHop + i) - (i64)kSize / 2;
				const bool inside = at >= 0 && at < (i64)frames;
				real[i] = inside ? left[at] * window[i] : 0.0f;
				imaginary[i] = inside ? right[at] * window[i] : 0.0f;
			}
			fft.Forward(real.data(), imaginary.data());
			for (usize band = 0; band < kBands; ++band) {
				f32 power = 0.0f;
				const usize end = std::max(edges[band + 1], edges[band] + 1);
				for (usize bin = edges[band]; bin < end; ++bin) {
					const usize mirror = kSize - bin;
					power += real[bin] * real[bin] + imaginary[bin] * imaginary[bin] + real[mirror] * real[mirror] + imaginary[mirror] * imaginary[mirror];
				}
				levels[hop][band] = power;
				loudest = std::max(loudest, power);
			}
		}
		const f32 silence = loudest * (f32)std::pow(10.0, kFloorDb / 10.0);
		for (Bands& hop : levels) {
			for (f32& level : hop)
				level = 10.0f * std::log10(level + silence);
		}
		return levels;
	}

	static usize FindAttack(const f32* left, const f32* right, usize frames, usize around) {
		constexpr usize kWindow = 48;
		const usize from = std::max(around, kSize / 2 + kWindow + 1) - kSize / 2;
		const usize to = std::min(around + kSize / 2, frames > kWindow ? frames - kWindow : 0);
		const auto change = [&](usize i) {
			const f64 l = left[i] - left[i - 1];
			const f64 r = right[i] - right[i - 1];
			return l * l + r * r;
		};
		if (from >= to)
			return around;
		f64 before = 0.0;
		f64 after = 0.0;
		for (usize i = 0; i < kWindow; ++i) {
			before += change(from - kWindow + i);
			after += change(from + i);
		}
		usize best = from;
		f64 steepest = 0.0;
		for (usize at = from; at < to; ++at) {
			const f64 rise = after / (before + 1e-7) * std::sqrt(after);
			if (rise > steepest) {
				steepest = rise;
				best = at;
			}
			before += change(at) - change(at - kWindow);
			after += change(at + kWindow) - change(at);
		}
		return best;
	}

	std::vector<u32> FindOnsets(const f32* left, const f32* right, usize frames, u32 rate) {
		std::vector<u32> onsets;
		if (frames < kSize)
			return onsets;
		const std::vector<Bands> levels = GetBandLevels(left, right, frames);
		std::vector<f32> rises(levels.size());
		for (usize hop = 1; hop < levels.size(); ++hop) {
			const Bands& before = levels[hop > 2 ? hop - 2 : 0];
			for (usize band = 0; band < kBands; ++band)
				rises[hop] += std::clamp(levels[hop][band] - before[band], 0.0f, kFullRiseDb) / kFullRiseDb / kBands;
		}
		const usize distance = (usize)(kDistanceMs * 0.001 * rate);
		constexpr usize kNear = 4;
		for (usize hop = 0; hop < rises.size(); ++hop) {
			if (rises[hop] < kThreshold)
				continue;
			const usize from = hop > kNear ? hop - kNear : 0;
			const usize to = std::min(hop + kNear + 1, rises.size());
			if (std::max_element(rises.begin() + from, rises.begin() + to) != rises.begin() + hop)
				continue;
			const usize onset = hop < 4 ? 0 : FindAttack(left, right, frames, (hop - 1) * kHop);
			if (onsets.empty() || onset >= onsets.back() + distance)
				onsets.push_back((u32)onset);
		}
		return onsets;
	}
}
