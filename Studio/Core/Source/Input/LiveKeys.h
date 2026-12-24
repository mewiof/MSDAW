#pragma once

#include "Base/Types.h"

#include <array>
#include <optional>
#include <vector>

namespace daw {
	class LiveKeys {
	public:
		static constexpr i32 kMaxOctave = 8;
		static constexpr i32 kVelocityStep = 20;

		static std::optional<u32> GetPlace(char letter);

		std::optional<u8> Press(char letter);
		std::optional<u8> Release(char letter);
		std::vector<u8> ReleaseAll();

		i32 GetOctave() const { return mOctave; }
		u8 GetVelocity() const { return (u8)mVelocity; }
		void ShiftOctave(i32 octaves);
		void ShiftVelocity(i32 steps);
	private:
		static constexpr u32 kPlaces = 16;

		i32 mOctave = 3;
		i32 mVelocity = 100;
		std::array<std::optional<u8>, kPlaces> mHeld;
	};
}
