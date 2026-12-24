#pragma once

#include "Edit/TrackEdits.h"
#include "Kit/Canvas.h"
#include "Screen/LaneSpace.h"
#include "Views/LevelMeter.h"
#include "Views/ValueControl.h"

#include <memory>
#include <optional>
#include <vector>

namespace daw {
	class TrackList;

	class TrackRow final : public Canvas, View {
	public:
		TrackRow(TrackList& list, Studio& studio, ElementHandle parent, TrackID track);

		void Update(const Track& track, const Lane& lane, f32 y, f32 width);
		void Rename();
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnDrag(Vec2 at) override;
		void OnRelease() override;
		void OnDoubleClick(Vec2 at) override;
		void OnRightClick(Vec2 at) override;
		bool OnWheel(Vec2 notches, Vec2 at) override;
		void OnPan(Vec2 distance) override;
		bool OnDragOver(Vec2 at) override;
		void OnDrop(Vec2 at) override;
	private:
		enum class Hand : u8 {
			None,
			Row,
			Height
		};
		std::optional<edits::DropSide> GetSide(Vec2 at) const;
		std::vector<TrackID> GetTargets() const;
		bool IsOnEdge(Vec2 at) const { return !mMaster && at.y >= mHeight - 4.0f && at.y < mHeight + 1.0f; }
		void ShowChooser();

		TrackList& mList;
		TrackID mTrack;
		Lane mLane;
		bool mMaster = false;
		bool mFolded = false;
		f32 mHeight = 0.0f;
		f32 mIndent = 0.0f;
		f32 mNameWidth = 0.0f;

		ElementHandle mName;
		IconButton mMute;
		IconButton mSolo;
		IconButton mAutomation;
		IconButton mClose;
		std::unique_ptr<ValueBox> mVolume;
		std::unique_ptr<ValueBox> mPan;
		ElementHandle mChooser;
		std::unique_ptr<ValueBox> mShownValue;
		ParamRef mShown;

		LevelMeter mMeter;

		Hand mHand = Hand::None;
		Vec2 mFrom;
		f32 mFromHeight = 0.0f;
		bool mCollapse = false;
	};
}
