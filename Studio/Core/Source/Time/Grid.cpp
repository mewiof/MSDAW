#include "Time/Grid.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numeric>

namespace daw::grid {
	static bool IsWhole(f64 value) {
		return std::abs(value - std::round(value)) < 1e-6;
	}

	f64 AdaptiveStep(f64 pixelsPerBeat, const TimeSignature& signature, f64 width) {
		constexpr f64 kFinest = 1.0 / 64.0;
		constexpr f64 kMostBars = 4.0;
		const f64 bar = signature.GetBeatsPerBar();
		for (f64 step = kFinest; step < bar; step *= 2.0) {
			if (IsWhole(bar / step) && step * pixelsPerBeat >= width)
				return step;
		}
		f64 step = bar;
		while (step < bar * kMostBars && step * pixelsPerBeat < width)
			step *= 2.0;
		return step;
	}

	f64 Step(const GridSetting& setting, f64 pixelsPerBeat, const TimeSignature& signature) {
		if (setting.automatic)
			return AdaptiveStep(pixelsPerBeat, signature);
		return 4.0 * std::max(setting.numerator, 1u) / std::max(setting.denominator, 1u);
	}

	std::pair<u32, u32> GetFraction(const GridSetting& setting, f64 pixelsPerBeat, const TimeSignature& signature) {
		if (!setting.automatic)
			return {setting.numerator, setting.denominator};
		constexpr u32 kParts = 1024;
		const u32 parts = (u32)std::lround(Step(setting, pixelsPerBeat, signature) / 4.0 * kParts);
		const u32 common = std::gcd(parts, kParts);
		return {parts / common, kParts / common};
	}

	Mark GetMark(f64 beat, const TimeSignature& signature) {
		if (IsWhole(beat / signature.GetBeatsPerBar()))
			return Mark::Bar;
		return IsWhole(beat * signature.denominator / 4.0) ? Mark::Beat : Mark::Part;
	}

	f64 Snap(f64 beat, f64 step) {
		if (step <= 0.0)
			return std::max(beat, 0.0);
		return std::max(std::round(beat / step) * step, 0.0);
	}

	f64 SnapDown(f64 beat, f64 step) {
		if (step <= 0.0)
			return std::max(beat, 0.0);
		return std::max(std::floor(beat / step + 1e-9) * step, 0.0);
	}

	std::string FormatPosition(f64 beat, const TimeSignature& signature) {
		const f64 beatsPerBar = signature.GetBeatsPerBar();
		const f64 unit = 4.0 / signature.denominator;
		beat = std::max(beat, 0.0) + 1e-9;
		const f64 bar = std::floor(beat / beatsPerBar);
		const f64 inBar = beat - bar * beatsPerBar;
		const f64 count = std::floor(inBar / unit);
		const f64 sixteenth = std::floor((inBar - count * unit) * 4.0);
		return std::format("{:.0f}.{:.0f}.{:.0f}", bar + 1.0, count + 1.0, sixteenth + 1.0);
	}

	std::string FormatTime(f64 seconds) {
		const i64 milliseconds = (i64)std::floor(std::max(seconds, 0.0) * 1000.0 + 1e-6);
		return std::format("{}:{:02}.{:03}", milliseconds / 60000, milliseconds / 1000 % 60, milliseconds % 1000);
	}
}
