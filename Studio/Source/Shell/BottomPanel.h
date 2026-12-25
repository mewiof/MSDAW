#pragma once

#include "Kit/Splitter.h"
#include "Shell/DevicePanel.h"
#include "Views/ClipPanel.h"

namespace daw {
	class BottomPanel final : View {
	public:
		BottomPanel(Studio& studio, ElementHandle parent);

		void Place();
		void Update();

		bool IsExpanded() const { return mExpanded && mPreferences.panelOpen && mWorkspace.panel == Workspace::Panel::Clip; }

		bool CanRun(Command command) const;
		void Run(Command command);
		bool IsOn(Command command) const;
	private:
		struct Tab {
			ElementHandle box;
			ElementHandle icon;
		};
		Tab AddTab(ElementHandle parent, Icon icon, std::string_view name, Workspace::Panel panel);
		void ShowTab(const Tab& tab, bool on);

		Splitter mSplitter;
		ElementHandle mRoot;
		Tab mDevicesTab;
		Tab mClipTab;
		IconButton mExpand;
		IconButton mFold;
		bool mExpanded = false;
		ElementHandle mBody;
		ElementHandle mDevicesBody;
		std::unique_ptr<DevicePanel> mDevices;
		ElementHandle mClipBody;
		std::unique_ptr<ClipPanel> mClip;
		f32 mFrom = 0.0f;
	};
}
