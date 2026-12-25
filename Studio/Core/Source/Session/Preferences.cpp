#include "Session/Preferences.h"

#include "Base/File.h"
#include "Base/JSON.h"
#include "Base/Log.h"
#include "Base/Text.h"
#include "Host/PluginLibrary.h"

#include <algorithm>
#include <charconv>

namespace daw {
	namespace {
		constexpr const char* kFile = "Settings.json";
		constexpr const char* kDamagedFile = "Settings.damaged.json";
		constexpr const char* kOldFile = "config.txt";

		void WriteList(JSONWriter& json, std::string_view name, const std::vector<std::string>& list) {
			json.Key(name).BeginArray();
			for (const std::string& item : list)
				json.Value(item);
			json.EndArray();
		}

		void ReadList(const JSONValue& json, std::string_view name, std::vector<std::string>& list) {
			if (!json[name].IsArray())
				return;
			list.clear();
			for (const JSONValue& item : json[name].Items()) {
				if (!item.AsString().empty())
					list.push_back(item.AsString());
			}
		}

		void ReadNumber(const JSONValue& json, std::string_view name, f32& value, f32 minimum, f32 maximum) {
			value = std::clamp(json[name].AsFloat(value), minimum, maximum);
		}
	}

	Preferences::Preferences() {
		pluginFolders = GetPluginFolders();
	}

	void Preferences::AddRecent(const std::filesystem::path& project) {
		const std::string path = PathText(project);
		RemoveRecent(path);
		recentProjects.insert(recentProjects.begin(), path);
		if (recentProjects.size() > kMaxRecent)
			recentProjects.resize(kMaxRecent);
	}

	void Preferences::RemoveRecent(const std::string& project) {
		std::erase_if(recentProjects, [&](const std::string& recent) { return MakePathKey(recent) == MakePathKey(project); });
	}

	void Preferences::Load(const std::filesystem::path& folder) {
		*this = {};
		std::string text;
		std::error_code error;
		if (const Status status = ReadFile(folder / kFile, text); !status) {
			mUnread = std::filesystem::exists(folder / kFile, error);
			if (mUnread)
				LogWarning("couldn't read the settings: {}", status.message);
			else if (ReadFile(folder / kOldFile, text))
				LoadOld(text);
			return;
		}
		constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
		if (text.starts_with(kByteOrderMark))
			text.erase(0, kByteOrderMark.size());
		JSONValue json;
		if (const Status status = JSONValue::Parse(text, json); !status) {
			mUnread = !std::filesystem::copy_file(folder / kFile, folder / kDamagedFile, std::filesystem::copy_options::overwrite_existing, error);
			LogWarning("couldn't read the settings: {} (see {})", status.message, mUnread ? kFile : kDamagedFile);
			return;
		}
		follow = json["follow"].AsBool(follow);
		followMode = json["followMode"].AsString() == "page" ? Follow::Page : Follow::Continuous;
		metronome = json["metronome"].AsBool(metronome);
		chaseNotes = json["chaseNotes"].AsBool(chaseNotes);
		computerKeyboard = json["computerKeyboard"].AsBool(computerKeyboard);
		ReadList(json, "ignoredInputs", ignoredInputs);
		nativeEditors = json["nativeEditors"].AsBool(nativeEditors);
		ReadList(json, "pluginFolders", pluginFolders);
		ReadList(json, "libraryFolders", libraryFolders);
		previewFiles = json["previewFiles"].AsBool(previewFiles);
		ReadNumber(json, "previewDb", previewDb, -60.0f, 6.0f);
		hearNotes = json["hearNotes"].AsBool(hearNotes);
		showVelocities = json["showVelocities"].AsBool(showVelocities);
		showNoteMap = json["showNoteMap"].AsBool(showNoteMap);
		maximized = json["maximized"].AsBool(maximized);
		ReadNumber(json, "interfaceScale", interfaceScale, 0.5f, 3.0f);
		libraryOpen = json["libraryOpen"].AsBool(libraryOpen);
		panelOpen = json["panelOpen"].AsBool(panelOpen);
		ReadNumber(json, "libraryWidth", libraryWidth, 120.0f, 1000.0f);
		ReadNumber(json, "panelHeight", panelHeight, 100.0f, 2000.0f);
		ReadNumber(json, "trackListWidth", trackListWidth, 180.0f, 600.0f);
		ReadNumber(json, "devicesSplit", devicesSplit, 0.05f, 0.95f);
		ReadNumber(json, "pluginsSplit", pluginsSplit, 0.05f, 0.95f);
		ReadList(json, "recentProjects", recentProjects);
		exportFolder = json["exportFolder"].AsString();
		exportFormat = (u32)std::clamp<i64>(json["exportFormat"].AsInteger(exportFormat), 0, 2);
		exportRate = (u32)std::clamp<i64>(json["exportRate"].AsInteger(exportRate), 0, 384000);
		exportDither = json["exportDither"].AsBool(exportDither);
		exportTail = json["exportTail"].AsBool(exportTail);
		controlChannel = json["controlChannel"].AsBool(controlChannel);
	}

	Status Preferences::Save(const std::filesystem::path& folder) const {
		if (mUnread)
			return Status::Error(std::string(kFile) + " couldn't be read at the start");
		JSONWriter json;
		json.BeginObject();
		json.Field("follow", follow);
		json.Field("followMode", followMode == Follow::Page ? "page" : "continuous");
		json.Field("metronome", metronome);
		json.Field("chaseNotes", chaseNotes);
		json.Field("computerKeyboard", computerKeyboard);
		WriteList(json, "ignoredInputs", ignoredInputs);
		json.Field("nativeEditors", nativeEditors);
		WriteList(json, "pluginFolders", pluginFolders);
		WriteList(json, "libraryFolders", libraryFolders);
		json.Field("previewFiles", previewFiles);
		json.Field("previewDb", previewDb);
		json.Field("hearNotes", hearNotes);
		json.Field("showVelocities", showVelocities);
		json.Field("showNoteMap", showNoteMap);
		json.Field("maximized", maximized);
		json.Field("interfaceScale", interfaceScale);
		json.Field("libraryOpen", libraryOpen);
		json.Field("panelOpen", panelOpen);
		json.Field("libraryWidth", libraryWidth);
		json.Field("panelHeight", panelHeight);
		json.Field("trackListWidth", trackListWidth);
		json.Field("devicesSplit", devicesSplit);
		json.Field("pluginsSplit", pluginsSplit);
		WriteList(json, "recentProjects", recentProjects);
		json.Field("exportFolder", exportFolder);
		json.Field("exportFormat", exportFormat);
		json.Field("exportRate", exportRate);
		json.Field("exportDither", exportDither);
		json.Field("exportTail", exportTail);
		json.Field("controlChannel", controlChannel);
		json.EndObject();
		std::error_code error;
		std::filesystem::create_directories(folder, error);
		return WriteFileAtomic(folder / kFile, json.GetText());
	}

	void Preferences::LoadOld(const std::string& text) {
		usize begin = 0;
		while (begin < text.size()) {
			const usize end = std::min(text.find('\n', begin), text.size());
			const std::string_view line = Trim(std::string_view(text).substr(begin, end - begin));
			begin = end + 1;
			const usize space = line.find(' ');
			if (space == std::string_view::npos)
				continue;
			const std::string_view key = line.substr(0, space);
			const std::string_view value = Trim(line.substr(space));
			const auto readSwitch = [&](bool& target, bool inverted) { target = (value != "0") != inverted; };
			if (key == "plugin_editors_native")
				readSwitch(nativeEditors, false);
			else if (key == "library_collapsed")
				readSwitch(libraryOpen, true);
			else if (key == "bottom_panel_collapsed")
				readSwitch(panelOpen, true);
			else if (key == "library_preview")
				readSwitch(previewFiles, false);
			else if (key == "library_folder")
				libraryFolders.emplace_back(value);
		}
	}
}
