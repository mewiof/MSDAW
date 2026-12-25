#include "Shell/BottomPanel.h"

#include <algorithm>

namespace daw {
	BottomPanel::BottomPanel(Studio& studio, ElementHandle parent) : View(studio), mSplitter(mKit, parent, true, [this] { mFrom = mPreferences.panelHeight; }, [this](f32 way) { mPreferences.panelHeight = std::clamp(mFrom - way, 140.0f, 900.0f); }), mRoot(mKit.Box(parent, "panel")) {
		const ElementHandle tabs = mKit.Box(mRoot, "panel-tabs");
		mDevicesTab = AddTab(tabs, Icon::Device, "Devices", Workspace::Panel::Devices);
		mClipTab = AddTab(tabs, Icon::Clip, "Clip", Workspace::Panel::Clip);
		mKit.Box(tabs, "fill");
		mExpand = IconButton(mKit, tabs, Icon::Expand, "", [this] { Run(Command::ExpandClip); });
		mFold = IconButton(mKit, tabs, Icon::ChevronDown, "Hide the panel", [this] { mPreferences.panelOpen = !mPreferences.panelOpen; });
		mBody = mKit.Box(mRoot, "column fill");
		mDevicesBody = mKit.Box(mBody, "column fill");
		mDevices = std::make_unique<DevicePanel>(studio, mDevicesBody);
		mClipBody = mKit.Box(mBody, "column fill");
		mClip = std::make_unique<ClipPanel>(studio, mClipBody);
	}

	BottomPanel::Tab BottomPanel::AddTab(ElementHandle parent, Icon icon, std::string_view name, Workspace::Panel panel) {
		Tab tab;
		tab.box = mKit.Box(parent, "tab");
		tab.icon = mKit.Picture(tab.box, icon, 13.0f, theme::kTextMuted);
		mKit.Label(tab.box, name, "tab-name");
		GetContext().Events(tab.box).onClick = [this, panel] {
			mPreferences.panelOpen = !mPreferences.panelOpen || mWorkspace.panel != panel;
			mWorkspace.panel = panel;
		};
		return tab;
	}

	void BottomPanel::ShowTab(const Tab& tab, bool on) {
		mKit.SetClass(tab.box, "tab-on", on);
		GetContext().SetTint(tab.icon, on ? theme::kAccent : theme::kTextMuted);
	}

	void BottomPanel::Place() {
		const bool open = mPreferences.panelOpen;
		const bool devices = mWorkspace.panel == Workspace::Panel::Devices;
		const bool expanded = IsExpanded();
		mKit.SetShown(mSplitter.GetElement(), open && !expanded);
		mKit.SetClass(mRoot, "fill", expanded);
		mKit.SetHeight(mRoot, open ? mPreferences.panelHeight : theme::kTabHeight);
		mKit.SetShown(mBody, open);
		mKit.SetShown(mDevicesBody, devices);
		mKit.SetShown(mClipBody, !devices);
	}

	void BottomPanel::Update() {
		const bool open = mPreferences.panelOpen;
		const bool devices = mWorkspace.panel == Workspace::Panel::Devices;
		const bool expanded = IsExpanded();
		ShowTab(mDevicesTab, open && devices);
		ShowTab(mClipTab, open && !devices);
		mKit.SetShown(mExpand.GetElement(), open && !devices);
		mExpand.SetIcon(expanded ? Icon::Shrink : Icon::Expand);
		mExpand.SetTooltip(expanded ? "Back to the arrangement" : "Use the full window");
		mFold.SetIcon(open ? Icon::ChevronDown : Icon::ChevronUp);
		mFold.SetTooltip(open ? "Hide the panel" : "Show the panel");
		if (open && devices)
			mDevices->Update();
		if (open && !devices)
			mClip->Update();
		else
			mClip->Rest();
		if ((mWorkspace.area == Area::Devices && (!open || !devices)) || (mWorkspace.area == Area::Notes && (!open || devices)))
			mWorkspace.area = Area::Arrangement;
	}

	bool BottomPanel::CanRun(Command command) const {
		switch (command) {
		case Command::TogglePanel:
		case Command::SwitchPanel:
		case Command::ExpandClip:
			return true;
		default:
			return mPreferences.panelOpen && mWorkspace.panel == Workspace::Panel::Clip && mClip->CanRun(command);
		}
	}

	void BottomPanel::Run(Command command) {
		switch (command) {
		case Command::TogglePanel:
			mPreferences.panelOpen = !mPreferences.panelOpen;
			break;
		case Command::SwitchPanel:
			mWorkspace.panel = mWorkspace.panel == Workspace::Panel::Devices ? Workspace::Panel::Clip : Workspace::Panel::Devices;
			mPreferences.panelOpen = true;
			break;
		case Command::ExpandClip:
			mExpanded = !IsExpanded();
			mWorkspace.panel = Workspace::Panel::Clip;
			mPreferences.panelOpen = true;
			break;
		default:
			mClip->Run(command);
			break;
		}
	}

	bool BottomPanel::IsOn(Command command) const {
		switch (command) {
		case Command::TogglePanel:
			return mPreferences.panelOpen;
		case Command::ExpandClip:
			return IsExpanded();
		default:
			return mClip->IsOn(command);
		}
	}
}
