#include "Cards/CardBody.h"

#include "Cards/AnalyzerBody.h"
#include "Cards/EQBody.h"
#include "Cards/KnobsBody.h"
#include "Cards/ModulatorBody.h"
#include "Cards/PhaserBody.h"
#include "Cards/PluginBody.h"
#include "Cards/RackBody.h"
#include "Cards/SidechainBody.h"

namespace daw {
	f64 CardBody::GetSetting(std::string_view name, f64 fallback) const {
		const auto found = mDocument.view.devices.find(mDevice);
		return found != mDocument.view.devices.end() ? found->second.Get(name, fallback) : fallback;
	}

	std::vector<f64> CardBody::GetLiveValues(const Device& device) const {
		std::vector<f64> values = device.values;
		mEngine.GetRuntime().VisitDriven([&](const ParamRef& param, f64 value) {
			if (param.owner == OwnerID(mDevice) && param.key < values.size())
				values[param.key] = value;
		});
		return values;
	}

	ValueControl& CardBody::AddControl(ElementHandle parent, ParamKey key) {
		return *mControls.emplace_back(MakeControl(mStudio, parent, GetParam(key)));
	}

	std::unique_ptr<CardBody> MakeCardBody(Studio& studio, ElementHandle parent, const Device& device, u32 depth) {
		if (device.GetPlugin())
			return std::make_unique<PluginBody>(studio, parent, device.id);
		if (device.GetRack())
			return std::make_unique<RackBody>(studio, parent, device, depth);
		if (device.GetModulator())
			return std::make_unique<ModulatorBody>(studio, parent, device.id);
		if (device.type == "EQEight")
			return std::make_unique<EQBody>(studio, parent, device.id);
		if (device.type == "AutoSidechain")
			return std::make_unique<SidechainBody>(studio, parent, device.id);
		if (device.type == "Analyzer")
			return std::make_unique<AnalyzerBody>(studio, parent, device.id);
		if (device.type == "Phaser")
			return std::make_unique<PhaserBody>(studio, parent, device.id);
		return std::make_unique<KnobsBody>(studio, parent, device);
	}
}
