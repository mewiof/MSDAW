#include "Views/TrackDrop.h"

#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"
#include "Edit/TrackEdits.h"
#include "Host/PluginFile.h"
#include "Library/FileBrowser.h"

#include <algorithm>
#include <format>

namespace daw {
	Ref<Device> TrackDrop::MakeDevice() const {
		const DragItem& item = mStudio.GetDragItem();
		if (item.device || item.files.size() != 1)
			return item.device;
		const std::filesystem::path& file = item.files.front();
		if (const ScannedFile* known = mSession.GetCatalog().Find(PathText(file)); known && !known->plugins.empty())
			return MakePluginDevice(known->plugins.front().ref);
		const PluginFileKind kind = InspectPluginFile(ResolvePluginPath(file));
		if (kind != PluginFileKind::VST2 && kind != PluginFileKind::VST3)
			return nullptr;
		PluginRef ref;
		ref.format = kind == PluginFileKind::VST2 ? PluginFormat::VST2 : PluginFormat::VST3;
		ref.path = PathText(file);
		ref.name = PathText(file.stem());
		return MakePluginDevice(std::move(ref));
	}

	std::string TrackDrop::Describe(TrackID id) const {
		const DragItem& item = mStudio.GetDragItem();
		const Track* track = find::TrackByID(mDocument.Get(), id);
		if (const Ref<Device> device = MakeDevice())
			return track ? std::format("Add {} to {}", GetDeviceTitle(*device), track->name) : std::format("Add {} to a new track", GetDeviceTitle(*device));
		if (!item.devices.empty())
			return track ? std::format("{} to {}", IsCopying() ? "Copy" : "Move", track->name) : std::string();
		if (item.files.empty())
			return {};
		if (ClassifyFile(item.files.front()) == FileKind::Project)
			return "Open the project";
		const bool usable = std::ranges::any_of(item.files, [](const std::filesystem::path& file) {
			const std::optional<FileKind> kind = ClassifyFile(file);
			return kind == FileKind::Audio || kind == FileKind::MIDI;
		});
		if (!usable)
			return {};
		if (track && !edits::AcceptsClips(*track))
			return {};
		return track ? "Insert here" : item.files.size() > 1 ? "Insert on new tracks" : "Insert on a new track";
	}

	void TrackDrop::Add(const Ref<Device>& device, const Workspace::Slot& slot) {
		mDocument.Apply(std::format("Add {}", GetDeviceTitle(*device)), [&](Draft& draft) {
			const OwnerID host = slot.owner ? slot.owner : OwnerID(edits::AddTrack(draft, mWorkspace.tracks.GetFocus(), GetDeviceTitle(*device)));
			edits::InsertDevice(draft, host, slot.index, device);
			if (device->type == "AutoSidechain")
				edits::GuessSidechainSource(draft, device->id);
		});
		const DevicePlace place = find::DeviceByID(mDocument.Get(), device->id);
		if (!place)
			return;
		mWorkspace.SelectDevice(place.track->id, device->id);
		mWorkspace.area = Area::Devices;
		mWorkspace.reveal = place.track->id;
	}

	std::string TrackDrop::DescribeDevice(OwnerID owner) const {
		const Project& project = mDocument.Get();
		if (const Ref<Device> device = MakeDevice())
			return edits::CanHold(project, owner, *device) ? std::format("Add {}", GetDeviceTitle(*device)) : std::string();
		const std::vector<DeviceID>& devices = mStudio.GetDragItem().devices;
		const bool fits = !devices.empty() && std::ranges::all_of(devices, [&](DeviceID id) {
			const DevicePlace place = find::DeviceByID(project, id);
			return place && edits::CanHold(project, owner, *place.device);
		});
		return !fits ? "" : IsCopying() ? "Copy here" : "Move here";
	}

	void TrackDrop::DropDevice(OwnerID owner, usize index) {
		if (DescribeDevice(owner).empty())
			return;
		if (const Ref<Device> device = MakeDevice()) {
			Add(device, {owner, index});
			return;
		}
		std::vector<DeviceID> devices = mStudio.GetDragItem().devices;
		mSession.Capture();
		if (IsCopying()) {
			const std::vector<Ref<Device>> copies = edits::CopyDevices(mDocument.Get(), devices);
			devices.clear();
			mDocument.Apply("Copy Devices", [&](Draft& draft) {
				for (usize i = 0; i < copies.size(); ++i) {
					edits::InsertDevice(draft, owner, index + i, copies[i]);
					devices.push_back(copies[i]->id);
				}
			});
		} else {
			mDocument.Apply("Move Devices", [&](Draft& draft) { edits::MoveDevices(draft, devices, owner, index); });
		}
		if (const DevicePlace place = find::DeviceByID(mDocument.Get(), devices.front()))
			mWorkspace.SelectDevice(place.track->id, devices.front());
		mWorkspace.devices.Set(devices);
		mWorkspace.area = Area::Devices;
	}

	void TrackDrop::Drop(TrackID id, std::optional<f64> beat) {
		if (Describe(id).empty())
			return;
		const DragItem item = mStudio.GetDragItem();
		if (const Ref<Device> device = MakeDevice()) {
			Add(device, {id});
			return;
		}
		if (!item.devices.empty()) {
			const Track* track = find::TrackByID(mDocument.Get(), id);
			DropDevice(OwnerID(id), track ? track->devices.size() : 0);
			return;
		}
		if (ClassifyFile(item.files.front()) == FileKind::Project) {
			mStudio.GetFlow().Open(item.files.front());
			return;
		}
		mSession.GetImport().Add(item.files, id, beat.value_or(mDocument.view.selectionStart));
	}
}
