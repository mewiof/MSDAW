#pragma once

#include "Base/Status.h"
#include "Base/Types.h"

#include <filesystem>
#include <string>
#include <vector>

namespace daw {
	struct Preferences {
		enum class Follow : u8 {
			Page,
			Continuous
		};
		static constexpr usize kMaxRecent = 10;

		Preferences();

		bool follow = false;
		Follow followMode = Follow::Continuous;
		bool metronome = false;
		bool chaseNotes = true;
		bool computerKeyboard = true;
		std::vector<std::string> ignoredInputs;

		bool nativeEditors = true;
		std::vector<std::string> pluginFolders;

		std::vector<std::string> libraryFolders;
		bool previewFiles = true;
		f32 previewDb = 0.0f;

		bool hearNotes = true;
		bool showVelocities = true;
		bool showNoteMap = true;

		bool maximized = true;
		f32 interfaceScale = 1.0f;
		bool libraryOpen = true;
		bool panelOpen = true;
		f32 libraryWidth = 220.0f;
		f32 panelHeight = 300.0f;
		f32 trackListWidth = 240.0f;
		f32 devicesSplit = 0.3f;
		f32 pluginsSplit = 0.5f;

		std::vector<std::string> recentProjects;
		std::string exportFolder;
		u32 exportFormat = 1;
		u32 exportRate = 0;
		bool exportDither = true;
		bool exportTail = true;

		bool controlChannel = false;

		void AddRecent(const std::filesystem::path& project);
		void RemoveRecent(const std::string& project);

		void Load(const std::filesystem::path& folder);
		Status Save(const std::filesystem::path& folder) const;

		bool operator==(const Preferences&) const = default;
	private:
		void LoadOld(const std::string& text);

		bool mUnread = false;
	};
}
