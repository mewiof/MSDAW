#include "Model/Pitch.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

	std::string GetPitchName(u32 pitch) {
		return std::format("{}{}", kNames[pitch % 12], (i32)(pitch / 12) - 1);
	}

	bool IsWhiteKey(u32 pitch) {
		return kNames[pitch % 12][1] == 0;
	}

	std::string DescribeFrequency(f64 hertz) {
		const f64 pitch = hertz > 0.0 ? 69.0 + 12.0 * std::log2(hertz / 440.0) : -1.0;
		if (pitch < -0.5)
			return {};
		const f64 nearest = std::max(std::round(pitch), 0.0);
		const i32 cents = (i32)std::lround((pitch - nearest) * 100.0);
		return cents == 0 ? GetPitchName((u32)nearest) : std::format("{} {:+}", GetPitchName((u32)nearest), cents);
	}
}
