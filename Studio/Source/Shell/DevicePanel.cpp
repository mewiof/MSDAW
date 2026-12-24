#include "Shell/DevicePanel.h"

#include "Edit/Clone.h"
#include "Edit/DeviceEdits.h"

#include <algorithm>

namespace daw {
	DevicePanel::DevicePanel(Studio& studio, ElementHandle parent) : View(studio), mRoot(mKit.Box(parent, "column fill")), mStrip(mKit.Box(mRoot, "strip")) {
		GetContext().Events(mStrip).onWheel = [this](Vec2 notches) {
			const ScrollBar bar = MakeBar();
			if (!bar.IsNeeded())
				return false;
			ScrollTo(bar.position - (notches.y + notches.x) * 100.0);
			return true;
		};
		mBar = std::make_unique<Bar>(*this, mRoot);
		mStudio.SetTarget(Area::Devices, this);
	}

	DevicePanel::~DevicePanel() {
		mStudio.SetTarget(Area::Devices, nullptr);
	}

	void DevicePanel::Update() {
		const Track* track = find::TrackByID(mDocument.Get(), mWorkspace.GetTrack(mDocument.Get()));
		if (!track)
			return;
		if (!mRow || !(mRow->GetOwner() == OwnerID(track->id))) {
			mRow = std::make_unique<CardRow>(mStudio, mStrip, track->id, 0);
			GetContext().SetScrollOffset(mStrip, Vec2(0.0f, 0.0f));
		}
		mRow->Update(track->devices);
		mKit.SetShown(mBar->GetElement(), MakeBar().IsNeeded());

		if (const DeviceID focus = mWorkspace.devices.GetFocus(); focus != mShown) {
			mShown = focus;
			mReveal = focus ? 3 : 0;
		}
		if (mReveal > 0 && --mReveal == 0) {
			if (const Card* card = mRow->Find(mShown)) {
				const ui::Rect box = mKit.GetBox(card->GetElement());
				const ui::Rect strip = mKit.GetBox(mStrip);
				const f64 position = MakeBar().position;
				if (box.x < strip.x || box.w > strip.w)
					ScrollTo(position + box.x - strip.x - 8.0);
				else if (box.x + box.w > strip.x + strip.w)
					ScrollTo(position + box.x + box.w - strip.x - strip.w + 8.0);
			}
		}
	}

	ScrollBar DevicePanel::MakeBar() const {
		const f64 room = mKit.GetBox(mStrip).w;
		const f64 total = mRow ? mKit.GetBox(mRow->GetElement()).w : room;
		const ui::Element* strip = mKit.GetContext().GetElement(mStrip);
		return {2.0, room - 4.0, std::max(total, room), room, strip ? strip->scrollOffset.x / mKit.GetScale() : 0.0};
	}

	void DevicePanel::ScrollTo(f64 position) {
		const ScrollBar bar = MakeBar();
		GetContext().SetScrollOffset(mStrip, Vec2((f32)std::clamp(position, 0.0, std::max(bar.total - bar.shown, 0.0)) * mKit.GetScale(), 0.0f));
	}

	void DevicePanel::Bar::Draw(Painter& painter) {
		const ScrollBar bar = mPanel.MakeBar();
		painter.Fill(painter.GetArea(), theme::kChrome);
		constexpr f32 kInset = 2.0f;
		painter.Fill({(f32)bar.GetThumb(), kInset, (f32)bar.GetThumbLength(), painter.GetHeight() - kInset * 2.0f}, IsHovered() ? theme::kPressed : theme::kHover, painter.GetHeight() / 2.0f - kInset);
	}

	void DevicePanel::Bar::OnPress(Vec2 at) {
		const ScrollBar bar = mPanel.MakeBar();
		mThumb = bar.GetThumb() - at.x;
		if (mThumb > 0.0 || mThumb < -bar.GetThumbLength())
			mThumb = -bar.GetThumbLength() * 0.5;
		OnDrag(at);
	}

	void DevicePanel::Bar::OnDrag(Vec2 at) {
		mPanel.ScrollTo(mPanel.MakeBar().ToPosition(at.x + mThumb));
	}

	bool DevicePanel::CanRun(Command command) const {
		const std::vector<DeviceID>& devices = mWorkspace.devices.Get();
		switch (command) {
		case Command::Cut:
		case Command::Copy:
		case Command::Duplicate:
		case Command::Delete:
		case Command::ToggleActive:
		case Command::Rename:
		case Command::Group:
			return !devices.empty();
		case Command::Paste:
			return !mWorkspace.copiedDevices.empty();
		case Command::SelectAll:
			return true;
		case Command::Ungroup: {
			const DevicePlace place = find::DeviceByID(mDocument.Get(), mWorkspace.devices.GetFocus());
			return place && place.device->GetRack() && edits::CanUngroup(*place.device);
		}
		case Command::Cancel:
			return !devices.empty();
		default:
			return false;
		}
	}

	void DevicePanel::Paste() {
		std::vector<Ref<Device>> copies = edits::CloneDevices(mWorkspace.copiedDevices);
		const Workspace::Slot slot = mWorkspace.FindSlot(mDocument.Get(), *copies.front());
		const TrackID track = mWorkspace.GetTrack(mDocument.Get());
		const std::vector<DeviceID> added = mDocument.Apply(copies.size() > 1 ? "Paste Devices" : "Paste Device", [&](Draft& draft) {
			std::vector<DeviceID> ids;
			usize at = slot.index;
			for (const Ref<Device>& copy : copies) {
				if (edits::InsertDevice(draft, slot.owner ? slot.owner : OwnerID(track), at, copy))
					ids.push_back(copy->id);
				at += at != (usize)-1;
			}
			return ids;
		});
		mWorkspace.devices.Set(added);
	}

	void DevicePanel::Run(Command command) {
		const std::vector<DeviceID> devices = mWorkspace.devices.Get();
		const bool many = devices.size() > 1;
		switch (command) {
		case Command::Cut:
		case Command::Copy:
			mSession.Capture();
			mWorkspace.copiedDevices = edits::CopyDevices(mDocument.Get(), devices);
			if (command == Command::Cut)
				mDocument.Apply(many ? "Cut Devices" : "Cut Device", [&](Draft& draft) { edits::RemoveDevices(draft, devices); });
			break;
		case Command::Paste:
			Paste();
			break;
		case Command::Duplicate:
			mSession.Capture();
			mWorkspace.devices.Set(mDocument.Apply(many ? "Duplicate Devices" : "Duplicate Device", [&](Draft& draft) { return edits::DuplicateDevices(draft, devices); }));
			break;
		case Command::Delete:
			mDocument.Apply(many ? "Delete Devices" : "Delete Device", [&](Draft& draft) { edits::RemoveDevices(draft, devices); });
			break;
		case Command::ToggleActive: {
			const bool on = std::ranges::none_of(devices, [&](DeviceID id) { return find::DeviceByID(mDocument.Get(), id).device->enabled; });
			mDocument.Apply(on ? "Turn Device On" : "Turn Device Off", [&](Draft& draft) { edits::SetDevicesEnabled(draft, devices, on); });
			break;
		}
		case Command::Rename:
			if (Card* card = mRow ? mRow->Find(mWorkspace.devices.GetFocus()) : nullptr)
				card->Rename();
			break;
		case Command::Group:
			if (const DeviceID rack = mDocument.Apply("Group Devices", [&](Draft& draft) { return edits::GroupDevices(draft, devices); }))
				mWorkspace.devices.Select(rack);
			break;
		case Command::Ungroup:
			mWorkspace.devices.Set(mDocument.Apply("Ungroup", [&](Draft& draft) { return edits::UngroupRack(draft, mWorkspace.devices.GetFocus()); }));
			break;
		case Command::SelectAll: {
			const DevicePlace place = find::DeviceByID(mDocument.Get(), mWorkspace.devices.GetFocus());
			const Track* track = find::TrackByID(mDocument.Get(), mWorkspace.GetTrack(mDocument.Get()));
			std::vector<DeviceID> all;
			for (const Ref<Device>& device : place && place.chain ? place.chain->devices : track->devices)
				all.push_back(device->id);
			mWorkspace.devices.Set(std::move(all), mWorkspace.devices.GetFocus());
			break;
		}
		case Command::Cancel:
			mWorkspace.devices.Clear();
			break;
		default:
			break;
		}
	}
}
