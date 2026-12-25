#pragma once

#include "Edit/NoteEdits.h"
#include "Views/TimeCanvas.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace daw {
	class PianoRoll final : public TimeCanvas, public CommandTarget {
	public:
		struct Layer {
			ClipID clip;
			SequenceID sequence;
			std::string name;
			Paint paint;
			f64 start = 0.0;
			f64 end = 0.0;
			f64 zero = 0.0;
			bool focused = false;
		};

		PianoRoll(Studio& studio, ElementHandle parent);
		~PianoRoll() override;

		void Update();
		void Rest();

		const std::vector<Layer>& GetLayers() const { return mLayers; }
		void FocusClip(ClipID clip);
		GridSetting GetGrid() const;
		void SetGrid(const GridSetting& grid);
		f64 GetStep() const;
		f64 GetScale() const { return mTime.pixelsPerBeat; }

		bool CanRun(Command command) const override;
		void Run(Command command) override;
		bool IsOn(Command command) const override { return command == Command::DrawNotes && mDrawing; }
		bool PressKey(const KeyPress& press) override;
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnDrag(Vec2 at) override { MoveHand(at); }
		void OnRelease() override;
		void OnDoubleClick(Vec2 at) override;
		void OnRightClick(Vec2 at) override;
		bool OnWheel(Vec2 notches, Vec2 at) override;

		const TimeView& GetTime() const override { return mTime; }
		void SetTime(const TimeView& time) override;
		f64 GetEnd() const override;
		void ScrollDown(f32 distance) override;
		bool IsCarrying() const override;
		void MoveHand(Vec2 at) override;
	private:
		enum class Part : u8 {
			None,
			Ruler,
			Keys,
			Velocities,
			Map,
			Bar,
			SideBar,
			Note,
			NoteStart,
			NoteEnd,
			Layer,
			Grid,
			Drawn
		};
		struct Hit {
			Part part = Part::None;
			NoteID note = {};
			ClipID clip = {};
		};
		Hit Find(Vec2 at) const;
		SystemCursor GetCursor(Part part) const;
		NoteID FindStem(f32 x) const;

		void CollectLayers();
		const Layer* GetFocus() const;
		const Sequence* GetSequence() const;
		const Note* FindNote(NoteID note) const;
		void Center();

		ui::Rect GetGridArea() const;
		ui::Rect GetMapArea() const;
		f32 GetVelocityTop() const;
		f32 ToY(f64 pitch) const { return GetGridArea().y + (f32)(127.0 - pitch) * mRow - mScroll; }
		i32 ToPitch(f32 y) const { return 127 - (i32)std::floor((y - GetGridArea().y + mScroll) / mRow); }
		f32 ToVelocityY(f64 velocity) const;
		f64 ToSongBeat(f32 x) const;
		ScrollBar MakeBar() const;
		ScrollBar MakeSideBar() const;

		void DrawRows(Painter& painter);
		void DrawLayers(Painter& painter);
		void DrawNotes(Painter& painter);
		void DrawTop(Painter& painter);
		void DrawKeys(Painter& painter);
		void DrawVelocities(Painter& painter);
		void DrawMap(Painter& painter);
		ui::Rect GetMapRange() const;

		void PressNote(NoteID note, KeyMod mods);
		void DragNotes(Vec2 at, f64 beats, f64 step);
		void PaintVelocities(Vec2 at);
		void JumpTo(Vec2 at);
		f64 GetStep(bool snap) const { return snap ? GetStep() : 0.0; }
		void Sound(i32 pitch, u8 velocity);
		void Silence();

		std::vector<Layer> mLayers;
		TimeView mTime = {0.0, 100.0};
		f32 mRow = 16.0f;
		f32 mScroll = 0.0f;
		ClipID mCentered;
		bool mDrawing = false;

		Part mHand = Part::None;
		bool mMoved = false;
		Vec2 mFrom;
		Vec2 mLast;
		f64 mFromBeat = 0.0;
		i32 mFromPitch = 0;
		NoteID mGrabbed;
		f64 mGrabbedStart = 0.0;
		f64 mGrabbedEnd = 0.0;
		f64 mHeldStart = 0.0;
		u8 mGrabbedPitch = 0;
		u8 mGrabbedVelocity = 100;
		edits::NoteIDs mHeld;
		enum class After : u8 {
			Nothing,
			Collapse,
			Toggle
		};
		After mAfter = After::Nothing;
		edits::NoteIDs mBefore;
		f64 mToBeat = 0.0;
		i32 mToPitch = 0;
		std::unordered_map<NoteID, u8> mPainted;
		f64 mThumb = 0.0;
		i32 mSounding = -1;
	};
}
