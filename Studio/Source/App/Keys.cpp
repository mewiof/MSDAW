#include "App/Keys.h"

namespace daw {
	namespace {
		constexpr std::string_view kSigns = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

		constexpr bool IsBetween(auto value, auto first, auto last) {
			return value >= first && value <= last;
		}
	}

	std::string_view GetKeyName(Key key) {
		if (IsBetween(key, Key::A, Key::D9))
			return kSigns.substr((usize)key - (usize)Key::A, 1);
		return key == Key::Unknown ? std::string_view() : ToString(key);
	}

	std::string_view GetKeyName(u32 virtualKey) {
		if (IsBetween(virtualKey, (u32)'A', (u32)'Z'))
			return kSigns.substr(virtualKey - 'A', 1);
		if (IsBetween(virtualKey, (u32)'0', (u32)'9'))
			return kSigns.substr(26 + virtualKey - '0', 1);
		if (IsBetween(virtualKey, 0x70u, 0x7Bu))
			return ToString((Key)((u32)Key::F1 + virtualKey - 0x70));
		switch (virtualKey) {
		case 0x08:
			return "Backspace";
		case 0x09:
			return "Tab";
		case 0x0D:
			return "Enter";
		case 0x1B:
			return "Escape";
		case 0x20:
			return "Space";
		case 0x2E:
			return "Delete";
		case 0xBC:
			return "Comma";
		default:
			return {};
		}
	}

	KeyPress MakeKeyPress(std::string_view key, KeyMod mods) {
		return {key, HasFlag(mods, KeyMod::Ctrl), HasFlag(mods, KeyMod::Shift), HasFlag(mods, KeyMod::Alt)};
	}
}
