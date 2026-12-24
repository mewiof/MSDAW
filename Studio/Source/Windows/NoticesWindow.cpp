#include "Windows/NoticesWindow.h"

#include "Base/Text.h"
#include "Windows/OwnNotices.h"

namespace daw {
	NoticesWindow::NoticesWindow(Studio& studio, ElementHandle root) : View(studio), mWindow(mKit, root, "Third Party", Vec2(800.0f, 480.0f)), mRow(mKit.Box(mWindow.GetBody(), "row-top fill")), mNames(*this, mRow) {
		const ElementHandle side = mKit.Box(mRow, "notice-side");
		const ElementHandle head = mKit.Box(side, "row");
		mName = mKit.Label(head, "", "label name fill");
		mLicense = mKit.Label(head, "", "caption");
		mRole = mKit.Label(side, "", "caption notice-role");
		mLink = mKit.Button(side, "", [this] { Application::OpenURL(mEntries[mShown].url); }, "notice-link");
		mText = std::make_unique<Lines>(*this, side);
	}

	void NoticesWindow::SetOpen(bool open) {
		mWindow.SetOpen(open);
		if (!open || !mEntries.empty())
			return;
		for (const OwnNotice& own : GetOwnNotices())
			mEntries.push_back({{own.name, "", own.license, own.role, own.text}, own.url});
		for (Notice& notice : SplitNotices(GetEngineNotices()))
			mEntries.push_back({std::move(notice), ""});
		Show(0);
	}

	void NoticesWindow::Show(usize entry) {
		constexpr usize kColumns = 84;
		mShown = entry;
		const Entry& shown = mEntries[entry];
		mKit.SetText(mName, shown.notice.name);
		mKit.SetText(mLicense, shown.notice.license);
		mKit.SetText(mRole, shown.notice.role);
		mKit.SetText(mLink, shown.url);
		mKit.SetShown(mLink, !shown.url.empty());
		mLines = WrapLines(shown.notice.text, kColumns);
		mText->ScrollToTop();
	}

	void NoticesWindow::Names::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) {
		const bool shown = row == mWindow.mShown;
		if (shown) {
			painter.Fill(area, theme::kHover);
			painter.Fill({area.x, area.y, 2.0f, area.h}, theme::kAccent);
		} else if (hovered) {
			painter.Fill(area, theme::kGhostHover);
		}
		painter.Text({area.x + 10.0f, area.y, area.w - 14.0f, area.h}, mWindow.mEntries[row].notice.name, {.size = theme::kFontBody, .paint = shown ? theme::kText : theme::kTextMuted});
	}

	void NoticesWindow::Lines::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool) {
		painter.Text({area.x + 10.0f, area.y, area.w - 14.0f, area.h}, mWindow.mLines[row], {.size = theme::kFontCaption, .paint = theme::kTextMuted});
	}
}
