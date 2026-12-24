#pragma once

#include "App/View.h"
#include "Base/Notices.h"
#include "Kit/FloatingWindow.h"
#include "Kit/ListView.h"

#include <memory>
#include <string>
#include <vector>

namespace daw {
	class NoticesWindow final : View {
	public:
		NoticesWindow(Studio& studio, ElementHandle root);

		bool IsOpen() const { return mWindow.IsOpen(); }
		void SetOpen(bool open);
		void Update() { mWindow.Update(); }
	private:
		struct Entry {
			Notice notice;
			std::string url;
		};

		class Names final : public ListView {
		public:
			Names(NoticesWindow& window, ElementHandle parent) : ListView(window.mKit, parent, "notice-names"), mWindow(window) {}
		protected:
			usize GetRowCount() const override { return mWindow.mEntries.size(); }
			void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
			void OnRowPress(usize row, Vec2) override { mWindow.Show(row); }
		private:
			NoticesWindow& mWindow;
		};

		class Lines final : public ListView {
		public:
			Lines(NoticesWindow& window, ElementHandle parent) : ListView(window.mKit, parent, "notice-text", 15.0f), mWindow(window) {}
		protected:
			usize GetRowCount() const override { return mWindow.mLines.size(); }
			void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
		private:
			NoticesWindow& mWindow;
		};

		void Show(usize entry);

		FloatingWindow mWindow;
		std::vector<Entry> mEntries;
		std::vector<std::string> mLines;
		usize mShown = 0;
		ElementHandle mRow;
		Names mNames;
		ElementHandle mName;
		ElementHandle mLicense;
		ElementHandle mRole;
		ElementHandle mLink;
		std::unique_ptr<Lines> mText;
	};
}
