#pragma once

#include "Base/Types.h"

#include <span>
#include <string>
#include <string_view>

namespace daw {
	enum class Command : u8 {
		None,

		NewProject,
		OpenProject,
		SaveProject,
		SaveProjectAs,
		FindMissingFiles,
		ExportAudio,
		Exit,

		Undo,
		Redo,
		Cut,
		Copy,
		Paste,
		Duplicate,
		Delete,
		SelectAll,
		Rename,
		ToggleActive,
		Group,
		Ungroup,
		Cancel,

		AddTrack,
		AddClip,
		SplitClips,
		LoopSelection,
		RenderTrack,

		Quantize,
		Legato,
		DrawNotes,

		TogglePlay,
		PlayFromMarker,
		Stop,
		ToggleRecord,
		ToggleLoop,
		ToggleFollow,
		ToggleMetronome,
		TapTempo,
		RestoreAutomation,
		ToggleKeyboard,

		ToggleLibrary,
		FindInLibrary,
		TogglePanel,
		SwitchPanel,
		ExpandClip,
		ShowLastParameter,
		ShowHistory,
		ShowSettings,
		ShowNotices,

		Count
	};

	struct CommandInfo {
		Command command = Command::None;
		// never rename (used by scripts)
		const char* id = "";
		const char* label = "";
		const char* keys = "";
	};

	struct KeyPress {
		std::string_view key;
		bool ctrl = false;
		bool shift = false;
		bool alt = false;
	};

	namespace commands {
		std::span<const CommandInfo> GetAll();
		const CommandInfo& Get(Command command);
		Command FindByID(std::string_view id);
		Command FindByKeys(const KeyPress& press);
		std::string GetShortcut(Command command);
	}
}
