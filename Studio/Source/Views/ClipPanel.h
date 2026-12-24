#pragma once

#include "Kit/FileDialog.h"
#include "Views/GridControl.h"
#include "Views/PianoRoll.h"
#include "Views/SoundPanel.h"

namespace daw {
	class ClipPanel final : View {
	public:
		ClipPanel(Studio& studio, ElementHandle parent);

		void Update();
		void Rest() { mRoll->Rest(); }

		bool CanRun(Command command) const { return (command == Command::DrawNotes || command == Command::Quantize || command == Command::Legato) && mRoll->CanRun(command); }
		void Run(Command command) { mRoll->Run(command); }
		bool IsOn(Command command) const { return mRoll->IsOn(command); }
	private:
		void Rename();
		void Locate();
		void ShowTools();
		void ShowClips();
		std::string Describe(const Clip& clip);

		ElementHandle mRoot;
		ElementHandle mNothing;
		ElementHandle mSide;
		IconButton mOn;
		ElementHandle mName;
		ElementHandle mInfo;
		ClipID mClip;

		ElementHandle mTools;
		ElementHandle mLinked;
		ElementHandle mLinkedText;
		std::unique_ptr<GridControl> mGrid;
		ElementHandle mDraw;
		ElementHandle mHear;
		ElementHandle mVelocities;
		ElementHandle mMap;
		ElementHandle mChips;
		std::vector<PianoRoll::Layer> mShown;
		ElementHandle mRollBox;
		std::unique_ptr<PianoRoll> mRoll;

		ElementHandle mFileTools;
		ElementHandle mLocate;
		IconButton mPlay;
		ElementHandle mSoundBox;
		std::unique_ptr<SoundPanel> mSound;
		FileDialog mDialog;
	};
}
