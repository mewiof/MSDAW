#include "Screen/Commands.h"

#include <array>

namespace daw {
	static constexpr std::array<CommandInfo, (usize)Command::Count - 1> kCommands = {{
		{Command::NewProject, "new-project", "New Project", "Ctrl+N"},
		{Command::OpenProject, "open-project", "Open Project...", "Ctrl+O"},
		{Command::SaveProject, "save-project", "Save Project", "Ctrl+S"},
		{Command::SaveProjectAs, "save-project-as", "Save Project As...", "Ctrl+Shift+S"},
		{Command::FindMissingFiles, "find-missing-files", "Find Missing Files...", ""},
		{Command::ExportAudio, "export-audio", "Export Audio...", "Ctrl+Shift+R"},
		{Command::Exit, "exit", "Exit", ""},

		{Command::Undo, "undo", "Undo", "Ctrl+Z"},
		{Command::Redo, "redo", "Redo", "Ctrl+Y|Ctrl+Shift+Z"},
		{Command::Cut, "cut", "Cut", "Ctrl+X"},
		{Command::Copy, "copy", "Copy", "Ctrl+C"},
		{Command::Paste, "paste", "Paste", "Ctrl+V"},
		{Command::Duplicate, "duplicate", "Duplicate", "Ctrl+D"},
		{Command::Delete, "delete", "Delete", "Delete|Backspace"},
		{Command::SelectAll, "select-all", "Select All", "Ctrl+A"},
		{Command::Rename, "rename", "Rename", "F2|Ctrl+R"},
		{Command::ToggleActive, "toggle-active", "Turn On/Off", "0"},
		{Command::Group, "group", "Group", "Ctrl+G"},
		{Command::Ungroup, "ungroup", "Ungroup", "Ctrl+Shift+G"},
		{Command::Cancel, "cancel", "Cancel", "Escape"},

		{Command::AddTrack, "add-track", "Add Track", "Ctrl+T"},
		{Command::AddClip, "add-clip", "Add MIDI Clip", "Ctrl+Shift+M"},
		{Command::SplitClips, "split-clips", "Split at Marker", "Ctrl+E"},
		{Command::LoopSelection, "loop-selection", "Loop Selection", "Ctrl+L"},
		{Command::RenderTrack, "render-track", "Render to New Track", ""},

		{Command::Quantize, "quantize", "Quantize", "Ctrl+U"},
		{Command::Legato, "legato", "Legato", "Ctrl+J"},
		{Command::DrawNotes, "draw-notes", "Draw Notes", "B"},

		{Command::TogglePlay, "toggle-play", "Play/Pause", "Space"},
		{Command::PlayFromMarker, "play-from-marker", "Play from Marker", "Ctrl+Space"},
		{Command::Stop, "stop", "Stop", ""},
		{Command::ToggleRecord, "toggle-record", "Record", "F9"},
		{Command::ToggleLoop, "toggle-loop", "Loop", ""},
		{Command::ToggleFollow, "toggle-follow", "Follow Playback", "Ctrl+Shift+F"},
		{Command::ToggleMetronome, "toggle-metronome", "Metronome", ""},
		{Command::TapTempo, "tap-tempo", "Tap Tempo", ""},
		{Command::RestoreAutomation, "restore-automation", "Restore Automation", ""},
		{Command::ToggleKeyboard, "toggle-keyboard", "Computer Keyboard", "M"},

		{Command::ToggleLibrary, "toggle-library", "Library", "Ctrl+B"},
		{Command::FindInLibrary, "find-in-library", "Find in Library", "Ctrl+F"},
		{Command::TogglePanel, "toggle-panel", "Bottom Panel", "Ctrl+Alt+P"},
		{Command::SwitchPanel, "switch-panel", "Device/Clip View", "Shift+Tab"},
		{Command::ExpandClip, "expand-clip", "Expand Clip View", "Ctrl+Alt+E"},
		{Command::ShowLastParameter, "show-last-parameter", "Automation of Last Parameter", ""},
		{Command::ShowHistory, "show-history", "History", "Ctrl+Alt+H"},
		{Command::ShowSettings, "show-settings", "Settings", "Ctrl+Comma"},
		{Command::ShowNotices, "show-notices", "Third Party", ""},
	}};

	namespace {
		template <typename Visit>
		bool ForEachKeys(std::string_view keys, Visit&& visit) {
			while (!keys.empty()) {
				const usize end = keys.find('|');
				if (visit(keys.substr(0, end)))
					return true;
				keys = end == std::string_view::npos ? std::string_view() : keys.substr(end + 1);
			}
			return false;
		}

		KeyPress Read(std::string_view keys) {
			KeyPress press;
			for (usize end = keys.find('+'); end != std::string_view::npos; end = keys.find('+')) {
				const std::string_view held = keys.substr(0, end);
				press.ctrl |= held == "Ctrl";
				press.shift |= held == "Shift";
				press.alt |= held == "Alt";
				keys = keys.substr(end + 1);
			}
			press.key = keys;
			return press;
		}
	}

	std::span<const CommandInfo> commands::GetAll() {
		return kCommands;
	}

	const CommandInfo& commands::Get(Command command) {
		static constexpr CommandInfo kNone;
		return command == Command::None || command == Command::Count ? kNone : kCommands[(usize)command - 1];
	}

	Command commands::FindByID(std::string_view id) {
		for (const CommandInfo& info : kCommands) {
			if (info.id == id)
				return info.command;
		}
		return Command::None;
	}

	Command commands::FindByKeys(const KeyPress& press) {
		for (const CommandInfo& info : kCommands) {
			const auto matches = [&](std::string_view keys) {
				const KeyPress wanted = Read(keys);
				return wanted.key == press.key && wanted.ctrl == press.ctrl && wanted.shift == press.shift && wanted.alt == press.alt;
			};
			if (ForEachKeys(info.keys, matches))
				return info.command;
		}
		return Command::None;
	}

	std::string commands::GetShortcut(Command command) {
		std::string text;
		ForEachKeys(Get(command).keys, [&](std::string_view keys) {
			text = keys;
			return true;
		});
		if (text.ends_with("Comma"))
			text.replace(text.size() - 5, 5, ",");
		return text;
	}
}
