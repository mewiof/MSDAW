#pragma once

#include "Shalltear.h"

#include "Screen/Commands.h"

namespace daw {
	std::string_view GetKeyName(Key key);
	std::string_view GetKeyName(u32 virtualKey);

	KeyPress MakeKeyPress(std::string_view key, KeyMod mods);
}
