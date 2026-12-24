#include "Input/LiveKeys.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace daw {
	std::optional<u32> LiveKeys::GetPlace(char letter) {
		constexpr std::string_view kLetters = "AWSEDFTGYHUJKOLP";
		static_assert(kLetters.size() == kPlaces);
		const usize place = kLetters.find(letter);
		return place == std::string_view::npos ? std::nullopt : std::optional((u32)place);
	}

	std::optional<u8> LiveKeys::Press(char letter) {
		const std::optional<u32> place = GetPlace(letter);
		if (!place || mHeld[*place])
			return std::nullopt;
		const i32 pitch = (mOctave + 1) * 12 + (i32)*place;
		if (pitch > 127)
			return std::nullopt;
		mHeld[*place] = (u8)pitch;
		return (u8)pitch;
	}

	std::optional<u8> LiveKeys::Release(char letter) {
		const std::optional<u32> place = GetPlace(letter);
		return place ? std::exchange(mHeld[*place], std::nullopt) : std::nullopt;
	}

	std::vector<u8> LiveKeys::ReleaseAll() {
		std::vector<u8> notes;
		for (std::optional<u8>& held : mHeld) {
			if (held)
				notes.push_back(*std::exchange(held, std::nullopt));
		}
		return notes;
	}

	void LiveKeys::ShiftOctave(i32 octaves) {
		mOctave = std::clamp(mOctave + octaves, 0, kMaxOctave);
	}

	void LiveKeys::ShiftVelocity(i32 steps) {
		mVelocity = std::clamp(mVelocity + steps * kVelocityStep, 1, 127);
	}
}
