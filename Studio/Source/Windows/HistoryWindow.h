#pragma once

#include "App/View.h"
#include "Kit/FloatingWindow.h"
#include "Kit/ListView.h"

namespace daw {
	class HistoryWindow final : View {
	public:
		HistoryWindow(Studio& studio, ElementHandle root);

		bool IsOpen() const { return mWindow.IsOpen(); }
		void SetOpen(bool open) { mWindow.SetOpen(open); }
		void Update();
	private:
		class Steps final : public ListView {
		public:
			Steps(HistoryWindow& window, ElementHandle parent) : ListView(window.mKit, parent), mWindow(window) {}
		protected:
			usize GetRowCount() const override { return mWindow.mDocument.GetHistory().GetStepCount(); }
			void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
			void OnRowPress(usize row, Vec2) override { mWindow.mDocument.JumpTo(row); }
		private:
			HistoryWindow& mWindow;
		};

		FloatingWindow mWindow;
		Steps mSteps;
		ElementHandle mCount;
		ElementHandle mClear;
		usize mSeen = 0;
	};
}
