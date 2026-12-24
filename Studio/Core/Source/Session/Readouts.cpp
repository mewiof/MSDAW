#include "Session/Readouts.h"

namespace daw {
	void Readouts::Update() {
		if (mDocument.GetRef() != mProject) {
			mProject = mDocument.GetRef();
			std::unordered_map<DeviceID, std::unique_ptr<AnalyzerReadout>> remaining;
			const auto collect = [&](const Device& device) {
				if (device.type == "Analyzer")
					remaining[device.id] = std::move(mReadouts[device.id]);
			};
			find::ForEachTrack(mProject->tracks, [&](const Track& track, u32) { find::ForEachDevice(track.devices, collect); });
			find::ForEachDevice(mProject->master->devices, collect);
			mReadouts = std::move(remaining);
		}
		for (auto& [id, readout] : mReadouts) {
			const DeviceRuntime* runtime = mEngine.GetRuntime().FindDevice(id);
			std::shared_ptr<AnalyzerMonitor> monitor = runtime && runtime->processor ? std::dynamic_pointer_cast<AnalyzerMonitor>(runtime->processor->GetMonitor()) : nullptr;
			if (!monitor)
				continue;
			if (!readout || &readout->GetMonitor() != monitor.get())
				readout = std::make_unique<AnalyzerReadout>(std::move(monitor));
			readout->RefreshLoudness();
		}
	}

	AnalyzerReadout* Readouts::Find(DeviceID device) const {
		const auto found = mReadouts.find(device);
		return found != mReadouts.end() ? found->second.get() : nullptr;
	}
}
