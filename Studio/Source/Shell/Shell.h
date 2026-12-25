#pragma once

#include "App/View.h"
#include "Shell/BottomPanel.h"
#include "Views/Arrangement.h"
#include "Views/Library.h"
#include "Views/MenuBar.h"
#include "Views/TransportBar.h"
#include "Windows/ExportDialog.h"
#include "Windows/HistoryWindow.h"
#include "Windows/MissingFiles.h"
#include "Windows/NoticesWindow.h"
#include "Windows/SettingsWindow.h"

namespace daw {
	class Shell final : View, public CommandTarget {
	public:
		Shell(Studio& studio, ElementHandle root);
		~Shell();

		void Update();
		void SetAudioRunning(bool running) { mTransport.SetAudioRunning(running); }

		bool CanRun(Command command) const override;
		void Run(Command command) override;
		bool IsOn(Command command) const override;
	private:
		void UpdateViews();

		ElementHandle mRoot;
		MenuBar mMenu;
		TransportBar mTransport;
		ElementHandle mMiddle;
		Library mLibrary;
		f32 mFrom = 0.0f;
		Splitter mSplitter;
		Arrangement mArrangement;
		BottomPanel mPanel;
		HistoryWindow mHistory;
		SettingsWindow mSettings;
		NoticesWindow mNotices;
		ExportDialog mExport;
		MissingFiles mMissing;
	};
}
