#include "Windows/HistoryWindow.h"

#include <format>

namespace daw {
	HistoryWindow::HistoryWindow(Studio& studio, ElementHandle root) : View(studio), mWindow(mKit, root, "History", Vec2(250.0f, 340.0f)), mSteps(*this, mWindow.GetBody()) {
		const ElementHandle bar = mKit.Box(mWindow.GetBody(), "window-bar");
		mCount = mKit.Label(bar, "", "caption fill");
		mClear = mKit.Button(bar, "Clear", [this] { mDocument.ClearHistory(); }, "button small-button clip-last");
		GetContext().SetTooltip(mClear, "Clear undo steps (project unchanged)");
	}

	void HistoryWindow::Update() {
		mWindow.Update();
		if (!mWindow.IsOpen())
			return;
		const History& history = mDocument.GetHistory();
		if (history.GetIndex() != mSeen)
			mSteps.Reveal(mSeen = history.GetIndex());
		const usize steps = history.GetStepCount() - 1;
		mKit.SetText(mCount, std::format("{} of {} {}", history.GetIndex(), steps, steps == 1 ? "step" : "steps"));
	}

	void HistoryWindow::Steps::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) {
		const History& history = mWindow.mDocument.GetHistory();
		const bool current = row == history.GetIndex();
		if (current) {
			painter.Fill(area, theme::kHover);
			painter.Fill({area.x, area.y, 2.0f, area.h}, theme::kAccent);
		} else if (hovered) {
			painter.Fill(area, theme::kGhostHover);
		}
		const std::string& label = history.GetLabel(row);
		painter.Text({area.x + 10.0f, area.y, area.w - 16.0f, area.h}, label.empty() ? "Opened" : label, {.size = theme::kFontBody, .paint = row > history.GetIndex() ? theme::kTextDim : theme::kText});
	}
}
