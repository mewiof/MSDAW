#pragma once

#include "Cards/CardRow.h"
#include "Kit/Canvas.h"
#include "Screen/TimeView.h"

namespace daw {
	class DevicePanel final : View, public CommandTarget {
	public:
		DevicePanel(Studio& studio, ElementHandle parent);
		~DevicePanel();

		void Update();

		bool CanRun(Command command) const override;
		void Run(Command command) override;
	private:
		class Bar final : public Canvas {
		public:
			explicit Bar(DevicePanel& panel, ElementHandle parent) : Canvas(panel.mKit, parent, "strip-bar"), mPanel(panel) {}
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
			void OnDrag(Vec2 at) override;
		private:
			DevicePanel& mPanel;
			f64 mThumb = 0.0;
		};
		ScrollBar MakeBar() const;
		void ScrollTo(f64 position);
		void Reveal(DeviceID device);
		void Paste();

		ElementHandle mRoot;
		ElementHandle mStrip;
		std::unique_ptr<CardRow> mRow;
		std::unique_ptr<Bar> mBar;
		DeviceID mShown;
	};
}
