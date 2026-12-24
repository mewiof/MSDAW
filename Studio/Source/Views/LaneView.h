#pragma once

#include "Screen/ClipDrag.h"
#include "Screen/LaneSpace.h"
#include "Views/ClipPainter.h"
#include "Views/CurveLane.h"
#include "Views/TimeCanvas.h"
#include "Views/TrackDrop.h"

#include <optional>

namespace daw {
	class LaneView final : public TimeCanvas, public CommandTarget {
	public:
		LaneView(Studio& studio, ElementHandle parent, LaneSpace& space);
		~LaneView() override;

		void Update();
		void RevealClip();

		bool CanRun(Command command) const override;
		void Run(Command command) override;
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnDrag(Vec2 at) override { MoveHand(at); }
		void OnRelease() override;
		void OnDoubleClick(Vec2 at) override;
		void OnRightClick(Vec2 at) override;
		bool OnDragOver(Vec2 at) override;
		void OnDrop(Vec2 at) override;

		const TimeView& GetTime() const override { return mTime; }
		void SetTime(const TimeView& time) override;
		f64 GetEnd() const override;
		void ScrollDown(f32 distance) override { mSpace.Scroll(mDocument.view, distance); }
		bool IsCarrying() const override;
		void MoveHand(Vec2 at) override;
	private:
		enum class Part : u8 {
			None,
			Ruler,
			LoopStart,
			LoopEnd,
			Loop,
			Bar,
			BarStart,
			BarEnd,
			SideBar,
			Clip,
			ClipStart,
			ClipEnd,
			FadeIn,
			FadeOut,
			Lane,
			Curve
		};
		struct Hit {
			Part part = Part::None;
			const Lane* lane = nullptr;
			ClipID clip = {};
		};
		Hit Find(Vec2 at) const;
		SystemCursor GetCursor(Part part) const;
		std::optional<CurveLane::Strip> FindStrip(const Lane& lane);
		f32 GetClipHeight(const Lane& lane) const { return (f32)lane.height - 1.0f; }

		void DrawLane(Painter& painter, const Lane& lane);
		void DrawClips(Painter& painter, const Track& track, f32 top, f32 height);
		void DrawGroup(Painter& painter, const Track& group, f32 top, f32 height);
		void DrawAutomation(Painter& painter, const Lane& lane);
		void DrawRecording(Painter& painter);
		void DrawHand(Painter& painter);
		void DrawDrop(Painter& painter);
		void DrawTop(Painter& painter);

		void PressClip(ClipID clip, KeyMod mods);
		void MoveBar(Vec2 at);
		bool Cancel();
		f64 GetStep(bool snap) const { return snap ? mStudio.GetStep() : 0.0; }
		ScrollBar MakeBar() const;
		ScrollBar MakeSideBar() const;

		void OpenLaneMenu(const Lane* lane, f64 beat);
		void SaveNotes();
		void OpenClipMenu(ClipID clip);
		void AddClip(TrackID track, f64 beat);
		void Paste(TrackID track, f64 beat);
		void RenameClips();

		LaneSpace& mSpace;
		ClipPainter mClips;
		CurveLane mCurves;
		TrackDrop mDrops;
		TimeView mTime;
		f64 mContent = 0.0;
		Ref<Project> mMeasured;

		Part mHand = Part::None;
		bool mMoved = false;
		Vec2 mFrom;
		f64 mFromBeat = 0.0;
		TrackID mFromTrack;
		ClipID mGrabbed;
		enum class After : u8 {
			Nothing,
			Collapse,
			Toggle
		};
		After mAfter = After::Nothing;
		ClipDrag mCarried;
		std::vector<ClipID> mBefore;
		f64 mToBeat = 0.0;
		TrackID mToTrack;
		f64 mLoopStart = 0.0;
		f64 mLoopEnd = 0.0;
		f64 mThumb = 0.0;
		TimeView mHeldTime;
		f64 mHeldEnd = 0.0;
	};
}
