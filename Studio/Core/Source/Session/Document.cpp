#include "Session/Document.h"

#include "Base/File.h"
#include "Base/Text.h"

#include <unordered_map>

namespace daw {
	void Document::EndDrag() {
		if (mDragOwner)
			mHistory.EndGesture(std::move(mDragLabel));
		mDragOwner = nullptr;
		mDragLabel.clear();
	}

	void Document::CancelDrag() {
		mHistory.CancelGesture();
		mDragOwner = nullptr;
		mDragLabel.clear();
	}

	void Document::Undo() {
		EndDrag();
		if (mHistory.CanUndo())
			mHistory.Undo();
	}

	void Document::Redo() {
		EndDrag();
		if (mHistory.CanRedo())
			mHistory.Redo();
	}

	void Document::JumpTo(usize step) {
		EndDrag();
		mHistory.JumpTo(step);
	}

	void Document::ClearHistory() {
		EndDrag();
		mHistory.Clear();
	}

	void Document::CopyView(const Draft::Copies& copies) {
		const auto copyEntry = [](auto& entries, u64 original, u64 copy) {
			if (const auto found = entries.find({original}); found != entries.end()) {
				const auto same = found->second;
				entries[{copy}] = same;
			}
		};
		const std::unordered_map<u64, u64> renewed(copies.begin(), copies.end());
		for (const auto& [original, copy] : copies) {
			copyEntry(view.tracks, original, copy);
			copyEntry(view.clipGrids, original, copy);
			copyEntry(view.devices, original, copy);
			if (const auto track = view.tracks.find({copy}); track != view.tracks.end()) {
				u64& shown = track->second.shown.owner.value;
				if (const auto found = renewed.find(shown); found != renewed.end())
					shown = found->second;
			}
		}
	}

	void Document::Take(ProjectFile file) {
		CancelDrag();
		mHistory.Reset(std::move(file.project));
		view = std::move(file.view);
		++mSerial;
	}

	void Document::New() {
		Take({MakeProject(), {}, false, {}});
		mPath.clear();
		mName = "Untitled";
	}

	Status Document::Open(const std::filesystem::path& path, std::vector<std::string>& warnings) {
		const std::filesystem::path full = MakeAbsolute(path);
		ProjectFile file;
		const Status status = LoadProject(full, file);
		if (!status)
			return status;
		warnings = std::move(file.warnings);
		mPath = file.legacy ? std::filesystem::path() : full;
		mName = PathText(full.stem());
		Take(std::move(file));
		return {};
	}

	Status Document::Save(const std::filesystem::path& path) {
		EndDrag();
		const std::filesystem::path full = MakeAbsolute(path);
		const Status status = SaveProject(full, Get(), view);
		if (!status)
			return status;
		mPath = full;
		mName = PathText(full.stem());
		mHistory.MarkSaved();
		return {};
	}

	void Document::Restore(ProjectFile file, const std::filesystem::path& path, std::string name) {
		Take(std::move(file));
		mPath = path;
		mName = std::move(name);
		mHistory.Touch();
	}
}
