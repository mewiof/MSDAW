#include "Session/Recovery.h"

#include "Base/File.h"
#include "Base/JSON.h"
#include "Base/Log.h"
#include "Base/Process.h"
#include "Base/Text.h"
#include "Format/ProjectFile.h"

#include <algorithm>
#include <charconv>
#include <format>

namespace daw {
	namespace {
		// plugin states copied for the background thread
		Ref<Project> Freeze(const Ref<Project>& project) {
			Draft draft(project);
			const auto freeze = [&](const Track& track) {
				find::ForEachDevice(track.devices, [&](const Device& device) {
					if (device.GetPlugin())
						draft.EditDevice(device.id)->GetPlugin()->state = std::make_shared<PluginStateCell>(*device.GetPlugin()->state);
				});
			};
			// walk the old version (edits free nodes of the draft)
			find::ForEachTrack(project->tracks, [&](const Track& track, u32) { freeze(track); });
			freeze(*project->master);
			return draft.Finish();
		}

		void Remove(const std::filesystem::path& file, const std::filesystem::path& note) {
			std::error_code error;
			std::filesystem::remove(file, error);
			std::filesystem::remove(note, error);
		}
	}

	std::filesystem::path Recovery::GetFile() const {
		return mFolder / std::format("{}-{}.msdaw", GetProcessNumber(), GetProcessStart(GetProcessNumber()));
	}

	std::filesystem::path Recovery::GetNote(const std::filesystem::path& file) {
		std::filesystem::path note = file;
		return note.replace_extension(".json");
	}

	bool Recovery::IsLeftBehind(const std::filesystem::path& file) {
		const std::string name = PathText(file.stem());
		const char* end = name.data() + name.size();
		u32 process = 0;
		u64 start = 0;
		const std::from_chars_result number = std::from_chars(name.data(), end, process);
		if (file.extension() != ".msdaw" || number.ec != std::errc())
			return false;
		// older versions wrote no start time
		const bool dated = number.ptr != end && std::from_chars(number.ptr + 1, end, start).ec == std::errc();
		return dated ? GetProcessStart(process) != start : !IsProcessRunning(process);
	}

	std::vector<Recovery::Copy> Recovery::Find() const {
		std::vector<Copy> copies;
		std::error_code error;
		for (const auto& entry : std::filesystem::directory_iterator(mFolder, error)) {
			if (!IsLeftBehind(entry.path()))
				continue;
			Copy copy;
			copy.file = entry.path();
			copy.time = entry.last_write_time(error);
			std::string text;
			JSONValue note;
			if (ReadFile(GetNote(copy.file), text) && JSONValue::Parse(text, note)) {
				copy.name = note["name"].AsString();
				copy.original = TextPath(note["path"].AsString());
			}
			if (copy.name.empty())
				copy.name = "Untitled";
			copies.push_back(std::move(copy));
		}
		std::ranges::sort(copies, std::greater(), &Copy::time);
		return copies;
	}

	Status Recovery::Restore(const Copy& copy, std::vector<std::string>& warnings) {
		std::string text;
		if (const Status status = ReadFile(copy.file, text); !status)
			return status;
		ProjectFile file;
		if (const Status status = ReadProject(text, {}, file); !status)
			return status;
		warnings = file.warnings;
		mDocument.Restore(std::move(file), copy.original, copy.name);
		mRestored = copy.file;
		mWritten = nullptr;
		mNext = -1.0;
		return {};
	}

	void Recovery::Discard(const Copy& copy) {
		Remove(copy.file, GetNote(copy.file));
	}

	bool Recovery::IsStale(const Device& device) {
		const PluginInstance* plugin = mPlugins.Find(device.id);
		if (!plugin)
			return false;
		const Device*& asked = mAsked[device.id];
		if (plugin->IsEditorOpen())
			asked = nullptr;
		return asked != &device;
	}

	void Recovery::Update(f64 seconds, bool busy) {
		if (mFolder.empty())
			return;
		if (!mDocument.IsModified()) {
			if (mWritten || !mRestored.empty())
				Forget();
			mNext = -1.0;
			return;
		}
		if (mNext < 0.0)
			mNext = seconds + kInterval;
		if (busy || mWriting || seconds < mNext)
			return;
		const Project& project = mDocument.Get();
		if (!mAsking) {
			mAsking = true;
			const auto collect = [&](const Track& track) {
				find::ForEachDevice(track.devices, [&](const Device& device) {
					if (device.GetPlugin() && IsStale(device))
						mAsk.push_back(device.id);
				});
			};
			find::ForEachTrack(project.tracks, [&](const Track& track, u32) { collect(track); });
			collect(*project.master);
		}
		if (!mAsk.empty()) {
			if (const DevicePlace place = find::DeviceByID(project, mAsk.back())) {
				mPlugins.Capture(*place.device);
				mAsked[mAsk.back()] = place.device;
			}
			mAsk.pop_back();
			return;
		}
		mAsking = false;
		mNext = seconds + kInterval;
		Write();
	}

	void Recovery::Write() {
		mWritten = mDocument.GetRef();
		mWriting = true;
		std::erase_if(mAsked, [this](const auto& entry) { return find::DeviceByID(*mWritten, entry.first).device != entry.second; });
		JSONWriter note;
		note.BeginObject();
		note.Field("name", mDocument.GetName());
		note.Field("path", PathText(mDocument.GetPath()));
		note.EndObject();
		mBackground.Run(
			[project = Freeze(mWritten), view = mDocument.view, note = note.TakeText(), file = GetFile()] {
				std::error_code error;
				std::filesystem::create_directories(file.parent_path(), error);
				const Status status = WriteFileAtomic(file, WriteProject(*project, view, {}));
				return status ? WriteFileAtomic(GetNote(file), note) : status;
			},
			[this, generation = mGeneration, file = GetFile()](const Status& status) {
				mWriting = false;
				if (!status)
					LogWarning("couldn't write a recovery copy: {}", status.message);
				if (generation != mGeneration)
					Remove(file, GetNote(file));
				else if (status)
					DropRestored();
			});
	}

	void Recovery::Forget() {
		if (mFolder.empty())
			return;
		++mGeneration;
		mWritten = nullptr;
		mAsking = false;
		mAsk.clear();
		mAsked.clear();
		mNext = -1.0;
		Remove(GetFile(), GetNote(GetFile()));
		DropRestored();
	}

	void Recovery::DropRestored() {
		if (const std::filesystem::path file = std::exchange(mRestored, {}); !file.empty())
			Remove(file, GetNote(file));
	}
}
