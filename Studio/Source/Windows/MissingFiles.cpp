#include "Windows/MissingFiles.h"

#include "Base/Text.h"
#include "Library/FileBrowser.h"

#include <algorithm>
#include <format>

namespace daw {
	void MissingFiles::Open() {
		if (!CanOpen())
			return;
		mMissing = mSession.GetMissingFiles();
		const ElementHandle body = mDialog.Open("Missing Files", 520.0f, [this] { StopSearch(); });
		mDialog.AddText("These files were not found. Click one to locate it (or search a folder for all of them).");
		mList = std::make_unique<List>(*this, body);
		mState = mKit.Label(body, "", "caption");
		mSearch = mDialog.AddSideButton("Search Folder...", [this] {
			if (mCancel)
				StopSearch();
			else
				PickFolder();
		});
		mDialog.AddButton("Close", [this] { StopSearch(); }, true);
	}

	void MissingFiles::Update() {
		mStudio.Report(mFiles.Update());
		if (mList && !mDialog.IsOpen())
			mList.reset();
		if (mDocument.GetSerial() != mAsked && !mStudio.GetFlow().IsBusy() && GetContext().GetOpenPopupCount() == 0 && !mSession.IsReadingFiles()) {
			mAsked = mDocument.GetSerial();
			Open();
		}
		if (!mList)
			return;
		mMissing = mSession.GetMissingFiles();
		if (mMissing.empty() && !mSession.IsReadingFiles()) {
			mDialog.Close();
			StopSearch();
			mStudio.Say("All files found");
			return;
		}
		mKit.SetText(mState, std::format("{} {} missing{}", mMissing.size(), mMissing.size() == 1 ? "is" : "are", mCancel ? ", searching" : ""));
		mKit.SetText(mSearch, mCancel ? "Stop" : "Search Folder...");
	}

	void MissingFiles::Locate(const std::string& file) {
		if (mFiles.IsOpen())
			return;
		const std::filesystem::path path = TextPath(file);
		FileDialog::Settings settings;
		settings.title = std::format("Where is {}?", PathText(path.filename()));
		settings.filters = {{PathText(path.filename()), PathText(path.filename())}, {"Sounds", GetAudioPattern()}, {"All files", "*.*"}};
		mFiles.Open(mStudio.GetNativeWindow(), std::move(settings), [this, file](const std::filesystem::path& picked) {
			const MovedFile known = {file, picked};
			std::vector<MovedFile> files = FollowMovedFile(known, mMissing);
			files.push_back(known);
			mSession.RelinkFiles(files);
		});
	}

	void MissingFiles::PickFolder() {
		if (mFiles.IsOpen())
			return;
		FileDialog::Settings settings;
		settings.kind = FileDialog::Kind::Folder;
		settings.title = "Folder to Search";
		mFiles.Open(mStudio.GetNativeWindow(), std::move(settings), [this](const std::filesystem::path& folder) { Search(folder); });
	}

	void MissingFiles::Search(const std::filesystem::path& folder) {
		StopSearch();
		mCancel = std::make_shared<std::atomic<bool>>(false);
		const auto search = [folder, missing = mMissing, cancel = mCancel] { return FindMovedFiles(folder, missing, cancel.get()); };
		mSession.GetBackground().Run(search, mLife.Guard([this, cancel = mCancel](std::vector<MovedFile> files) {
			if (*cancel)
				return;
			mCancel.reset();
			if (files.empty())
				mStudio.Say("None of them found in that folder");
			mSession.RelinkFiles(files);
		}));
	}

	void MissingFiles::StopSearch() {
		if (mCancel)
			*mCancel = true;
		mCancel.reset();
	}

	void MissingFiles::List::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) {
		if (hovered)
			painter.Fill(area, theme::kGhostHover);
		const std::filesystem::path path = TextPath(mOwner.mMissing[row]);
		const std::string name = PathText(path.filename());
		const f32 width = std::min(painter.Measure(name, {.size = theme::kFontBody}).x + 2.0f, area.w * 0.6f);
		painter.Text({area.x + 8.0f, area.y, width, area.h}, name, {.size = theme::kFontBody, .paint = theme::kText});
		painter.Text({area.x + width + 18.0f, area.y, area.w - width - 24.0f, area.h}, PathText(path.parent_path()), {.size = theme::kFontCaption, .paint = theme::kTextDim});
	}
}
