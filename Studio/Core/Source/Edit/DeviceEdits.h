#pragma once

#include "Edit/Draft.h"
#include "Model/Param.h"

#include <optional>
#include <string>
#include <vector>

namespace daw::edits {
	using DeviceIDs = std::vector<DeviceID>;

	u32 GetDepth(const Project& project, OwnerID host);
	bool CanHold(const Project& project, OwnerID host, const Device& device);

	bool InsertDevice(Draft& draft, OwnerID host, usize index, const Ref<Device>& device);
	DeviceIDs InsertDevices(Draft& draft, OwnerID host, usize index, const std::vector<Ref<Device>>& devices);
	void RemoveDevices(Draft& draft, const DeviceIDs& ids);
	bool MoveDevices(Draft& draft, const DeviceIDs& ids, OwnerID host, usize index);
	std::vector<Ref<Device>> CopyDevices(const Project& project, const DeviceIDs& ids);
	DeviceIDs DuplicateDevices(Draft& draft, const DeviceIDs& ids);
	void SetDevicesEnabled(Draft& draft, const DeviceIDs& ids, bool enabled);
	void SetDeviceName(Draft& draft, DeviceID id, std::string name);

	DeviceID GroupDevices(Draft& draft, const DeviceIDs& ids);
	bool CanUngroup(const Device& rack);
	DeviceIDs UngroupRack(Draft& draft, DeviceID rack);

	void PruneReferences(Draft& draft);

	const ParamSpec* FindSpec(const Project& project, const ParamRef& param);
	bool CanAutomate(const Project& project, const ParamRef& param);

	std::optional<f64> GetParam(const Project& project, const ParamRef& param);
	void SetParam(Draft& draft, const ParamRef& param, f64 value);

	void AddPanelControl(Draft& draft, DeviceID device, ParamKey key);
	void RemovePanelControl(Draft& draft, DeviceID device, ParamKey key);
	void SetPanel(Draft& draft, DeviceID device, std::vector<ParamKey> keys);

	ChainID AddChain(Draft& draft, DeviceID rack, std::string name);
	void RemoveChain(Draft& draft, ChainID id);
	void MoveChain(Draft& draft, ChainID id, usize index);

	bool CanMap(const Project& project, DeviceID rack, const ParamRef& target);
	void MapMacro(Draft& draft, DeviceID rack, u32 macro, const ParamRef& target, f64 minimum, f64 maximum, f64 position);
	void UnmapMacro(Draft& draft, DeviceID rack, u32 macro);
	void Unmap(Draft& draft, DeviceID rack, const ParamRef& target);
	void SetMappingRange(Draft& draft, DeviceID rack, const ParamRef& target, f64 minimum, f64 maximum);

	bool CanModulate(const Project& project, DeviceID modulator, const ParamRef& target);
	void AddTarget(Draft& draft, DeviceID modulator, const ParamRef& target, f64 minimum, f64 maximum);
	void RemoveTarget(Draft& draft, DeviceID modulator, const ParamRef& target);
	void SetSidechainSource(Draft& draft, DeviceID device, TrackID source);
	void GuessSidechainSource(Draft& draft, DeviceID device);
}
