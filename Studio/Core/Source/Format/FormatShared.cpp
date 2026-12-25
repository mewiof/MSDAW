#include "Format/FormatShared.h"

#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"
#include "Edit/NoteEdits.h"

#include <algorithm>
#include <format>

namespace daw::format {
	std::string PortablePath(std::string_view path) {
		std::string text(path);
		std::ranges::replace(text, '\\', '/');
		return text;
	}

	const std::string& SampleFinder::Find(const std::string& relative, const std::string& absolute) {
		const auto [found, isNew] = mFound.try_emplace(relative + '\n' + absolute);
		if (isNew)
			found->second = PathText(Search(relative, absolute));
		return found->second;
	}

	std::filesystem::path SampleFinder::Search(const std::string& relative, const std::string& absolute) const {
		const std::filesystem::path original = TextPath(absolute);
		std::error_code error;
		if (!mFolder.empty() && !relative.empty()) {
			const std::filesystem::path near = (mFolder / TextPath(PortablePath(relative))).lexically_normal();
			if (std::filesystem::is_regular_file(near, error))
				return near;
		}
		if (std::filesystem::is_regular_file(original, error) || mFolder.empty())
			return original;
		const std::filesystem::path sibling = mFolder / original.filename();
		return std::filesystem::is_regular_file(sibling, error) ? sibling : original;
	}

	f64 LimitTime(f64 value) {
		// damaged files have any number, 1 million beats are a week
		return std::clamp(value, 0.0, 1e6);
	}

	void LimitValues(Curve& curve, const ParamSpec* spec) {
		// plugin parameters have no spec (0..1)
		for (CurvePoint& point : curve.points)
			point.value = std::clamp(point.value, spec ? spec->minimum : 0.0, spec ? spec->maximum : 1.0);
	}

	Note CleanNote(Note note) {
		note.id = NoteID::New();
		note.start = LimitTime(note.start);
		note.duration = std::max(LimitTime(note.duration), edits::kMinNoteLength);
		note.velocity = std::clamp<u8>(note.velocity, 1, 127);
		note.pitch = std::min<u8>(note.pitch, 127);
		return note;
	}

	void SortTrack(Track& track) {
		std::stable_sort(track.clips.begin(), track.clips.end(), [](const Ref<Clip>& a, const Ref<Clip>& b) { return a->start < b->start; });
	}

	std::optional<ParamKey> FindKey(const Project& project, const ParamRef& param) {
		if (const Track* track = find::TrackByID(project, {param.owner.value})) {
			for (const MixerParam entry : {MixerParam::Volume, MixerParam::Pan, MixerParam::BPM}) {
				if (GetMixerSpec(entry).id == param.name && (entry != MixerParam::BPM || track->IsMaster()))
					return (ParamKey)entry;
			}
			return {};
		}
		if (find::ChainByID(project, {param.owner.value})) {
			for (const MixerParam entry : {MixerParam::Volume, MixerParam::Pan}) {
				if (GetMixerSpec(entry).id == param.name)
					return (ParamKey)entry;
			}
			return {};
		}
		const DevicePlace place = find::DeviceByID(project, {param.owner.value});
		if (!place)
			return {};
		if (place.device->GetPlugin())
			return param.key;
		const ParamSpec* spec = FindParam(*FindDeviceType(place.device->type), param.name);
		return spec ? std::optional(spec->key) : std::nullopt;
	}

	std::string GetSaveName(const Project& project, const ParamRef& param) {
		const ParamSpec* spec = edits::FindSpec(project, param);
		return spec ? spec->id : param.name;
	}

	void BindParamNames(Draft& draft, std::vector<std::string>& warnings) {
		std::vector<DeviceID> holders;
		const auto collect = [&](const Device& device) {
			if (device.GetRack() || device.GetModulator())
				holders.push_back(device.id);
		};
		find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) { find::ForEachDevice(track.devices, collect); });
		find::ForEachDevice(draft.Get().master->devices, collect);

		const auto bind = [&](const Device& holder, ParamRef& param) {
			const std::optional<ParamKey> key = FindKey(draft.Get(), param);
			if (key)
				param.key = *key;
			else
				warnings.push_back(std::format("{} doesn't control \"{}\" anymore (not in the project)", GetDeviceTitle(holder), param.name));
			return !key;
		};
		for (const DeviceID id : holders) {
			Device& device = *draft.EditDevice(id);
			if (Rack* rack = device.GetRack())
				std::erase_if(rack->mappings, [&](Mapping& mapping) { return bind(device, mapping.target); });
			if (Modulator* modulator = device.GetModulator())
				std::erase_if(modulator->targets, [&](ModulatorTarget& target) { return bind(device, target.param) || !edits::CanModulate(draft.Get(), id, target.param); });
		}
		edits::PruneReferences(draft);
	}
}
