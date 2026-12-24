#pragma once

#include "Kit/Splitter.h"
#include "Screen/LaneSpace.h"
#include "Views/LaneView.h"
#include "Views/TrackList.h"

namespace daw {
	class Arrangement final : View, public CommandTarget {
	public:
		Arrangement(Studio& studio, ElementHandle parent);

		void Update();

		bool CanRun(Command command) const override;
		void Run(Command command) override;
	private:
		ElementHandle mRoot;
		LaneSpace mSpace;
		LaneView mLanes;
		Splitter mSplitter;
		TrackList mTracks;
		f32 mFromWidth = 0.0f;
	};
}
