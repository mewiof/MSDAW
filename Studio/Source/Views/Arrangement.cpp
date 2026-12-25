#include "Views/Arrangement.h"

#include <algorithm>
#include <format>

namespace daw {
	Arrangement::Arrangement(Studio& studio, ElementHandle parent) : View(studio), mRoot(mKit.Box(parent, "arrangement")), mSpace({.ruler = theme::kRulerHeight, .footer = theme::kScrollBar}), mLanes(studio, mRoot, mSpace), mSplitter(mKit, mRoot, false, [this] { mFromWidth = mPreferences.trackListWidth; }, [this](f32 way) { mPreferences.trackListWidth = std::clamp(mFromWidth - way, 180.0f, 460.0f); }), mTracks(studio, mRoot, mSpace) {
		mStudio.SetTarget(Area::Arrangement, &mLanes);
	}

	void Arrangement::Update() {
		const f32 height = mKit.GetBox(mRoot).h;
		const bool visible = height > 0.0f;
		// commands use the lanes even if they're hidden
		mSpace.Update(mDocument.Get(), mDocument.view, height);
		if (visible) {
			if (const std::optional<TrackID> track = std::exchange(mWorkspace.reveal, std::nullopt))
				mSpace.Reveal(mDocument.view, *track);
			mLanes.Update();
			mTracks.Update();
		}

		if (std::optional<FileImport::Result> result = mSession.GetImport().Take()) {
			for (const std::string& error : result->errors)
				mStudio.Report(Status::Error(error));
			if (!result->clips.empty()) {
				mWorkspace.SelectClips(mDocument.Get(), std::move(result->clips));
				if (visible)
					mLanes.RevealClip();
			}
		}
	}

	bool Arrangement::CanRun(Command command) const {
		switch (command) {
		case Command::AddClip:
		case Command::SplitClips:
			return mLanes.CanRun(command);
		case Command::Group:
		case Command::Ungroup:
		case Command::RenderTrack:
			return mTracks.CanRun(command);
		default:
			return false;
		}
	}

	void Arrangement::Run(Command command) {
		if (command == Command::AddClip || command == Command::SplitClips)
			mLanes.Run(command);
		else
			mTracks.Run(command);
	}
}
