#pragma once

#include "Edit/TrackEdits.h"
#include "Screen/LaneSpace.h"
#include "Views/ColorPalette.h"
#include "Views/ParamPicker.h"
#include "Views/TrackDrop.h"
#include "Views/TrackRow.h"

#include <memory>
#include <unordered_map>

namespace daw {
	class TrackList final : View, public CommandTarget {
	public:
		TrackList(Studio& studio, ElementHandle parent, LaneSpace& space);
		~TrackList();

		void Update();
		ElementHandle GetElement() const { return mRoot; }

		bool CanRun(Command command) const override;
		void Run(Command command) override;

		LaneSpace& GetSpace() { return mSpace; }
		TrackDrop& GetDrops() { return mDrops; }
		ParamPicker& GetPicker() { return mPicker; }
		void PressTrack(TrackID track, KeyMod mods);
		void OpenMenu(TrackID track);
	private:
		class Ground final : public Canvas {
		public:
			Ground(TrackList& list, ElementHandle parent) : Canvas(list.mKit, parent, "track-ground"), mList(list) { TakeDrops(); }
		protected:
			void Draw(Painter& painter) override;
			void OnRightClick(Vec2 at) override;
			void OnDoubleClick(Vec2 at) override;
			bool OnWheel(Vec2 notches, Vec2 at) override;
			bool OnDragOver(Vec2 at) override;
			void OnDrop(Vec2 at) override;
		private:
			TrackList& mList;
		};

		LaneSpace& mSpace;
		TrackDrop mDrops;
		ParamPicker mPicker;
		ColorPalette mPalette;
		ElementHandle mRoot;
		ElementHandle mHead;
		ElementHandle mView;
		std::unique_ptr<Ground> mGround;
		std::unordered_map<TrackID, std::unique_ptr<TrackRow>> mRows;
		ElementHandle mFoot;
		std::unique_ptr<TrackRow> mMaster;
		TrackID mMasterID;
	};
}
