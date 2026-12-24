#pragma once

#include "Base/Types.h"

#include <string>

namespace daw {
	enum class Icon : u8 {
		None,
		Play,
		Pause,
		Stop,
		Record,
		Loop,
		Follow,
		Metronome,
		Keyboard,
		Automation,
		Speaker,
		SpeakerOff,
		Headphones,
		Close,
		Plus,
		Minus,
		More,
		Reset,
		Dice,
		Search,
		ChevronLeft,
		ChevronRight,
		ChevronUp,
		ChevronDown,
		CaretRight,
		CaretDown,
		Folder,
		AudioFile,
		MIDIFile,
		ProjectFile,
		Plug,
		Device,
		Rack,
		Window,
		Knob,
		List,
		Target,
		Clip,
		Note,
		Link,
		Warning,
		Power,
		Check,
		Expand,
		Shrink,
		Bars,
		Count
	};

	inline constexpr f32 kIconBox = 16.0f;

	std::string GetIconPath(Icon icon);
}
