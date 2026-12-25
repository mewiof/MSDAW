#include "Shell/Shell.h"

#include <algorithm>

namespace daw {
	Shell::Shell(Studio& studio, ElementHandle root) : View(studio), mRoot(root), mMenu(studio, root), mTransport(studio, root), mMiddle(mKit.Box(root, "middle")), mLibrary(studio, mMiddle), mSplitter(mKit, mMiddle, false, [this] { mFrom = mPreferences.libraryWidth; }, [this](f32 way) { mPreferences.libraryWidth = std::clamp(mFrom + way, 150.0f, 480.0f); }), mArrangement(studio, mMiddle), mPanel(studio, root), mHistory(studio, root), mSettings(studio, root), mNotices(studio, root), mExport(studio), mMissing(studio) {
		mKit.AddClasses(root, "app");
		studio.SetShell(this);
	}

	Shell::~Shell() {
		mStudio.SetShell(nullptr);
	}

	void Shell::Update() {
		const ElementHandle hovered = GetContext().GetHovered();
		UpdateViews();
		mKit.Settle();
		// something else can be under the mouse now
		if (!(GetContext().GetHovered() == hovered))
			UpdateViews();
	}

	void Shell::UpdateViews() {
		mLibrary.Place();
		mKit.SetShown(mSplitter.GetElement(), mPreferences.libraryOpen);
		mPanel.Place();
		mKit.SetShown(mMiddle, !mPanel.IsExpanded());
		mWorkspace.LeaveHiddenArea(mPreferences.libraryOpen, mPreferences.panelOpen, mPanel.IsExpanded());
		mKit.Settle();
		mMenu.Update();
		mTransport.Update();
		mLibrary.Update();
		mArrangement.Update();
		mPanel.Update();
		mHistory.Update();
		mSettings.Update();
		mNotices.Update();
		mExport.Update();
		mMissing.Update();
	}

	bool Shell::CanRun(Command command) const {
		switch (command) {
		case Command::ToggleLibrary:
		case Command::FindInLibrary:
		case Command::ShowHistory:
		case Command::ShowSettings:
		case Command::ShowNotices:
			return true;
		case Command::ExportAudio:
			return mExport.CanOpen();
		case Command::FindMissingFiles:
			return mMissing.CanOpen();
		case Command::Cancel:
			return mLibrary.CanRun(command);
		default:
			return mPanel.CanRun(command) || mArrangement.CanRun(command);
		}
	}

	void Shell::Run(Command command) {
		switch (command) {
		case Command::ToggleLibrary:
			mPreferences.libraryOpen = !mPreferences.libraryOpen;
			break;
		case Command::FindInLibrary:
			mLibrary.Focus();
			break;
		case Command::Cancel:
			mLibrary.Run(command);
			break;
		case Command::ShowHistory:
			mHistory.SetOpen(!mHistory.IsOpen());
			break;
		case Command::ShowSettings:
			mSettings.SetOpen(!mSettings.IsOpen());
			break;
		case Command::ShowNotices:
			mNotices.SetOpen(!mNotices.IsOpen());
			break;
		case Command::ExportAudio:
			mExport.Open();
			break;
		case Command::FindMissingFiles:
			mMissing.Open();
			break;
		default:
			if (mPanel.CanRun(command))
				mPanel.Run(command);
			else
				mArrangement.Run(command);
			break;
		}
	}

	bool Shell::IsOn(Command command) const {
		switch (command) {
		case Command::ToggleLibrary:
			return mPreferences.libraryOpen;
		case Command::ShowHistory:
			return mHistory.IsOpen();
		case Command::ShowSettings:
			return mSettings.IsOpen();
		default:
			return mPanel.IsOn(command);
		}
	}
}
