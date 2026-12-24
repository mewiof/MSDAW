#include "Devices/DeviceTypes.h"

#include "Base/Text.h"
#include "Devices/DeviceParams.h"

#include <algorithm>

namespace daw {
	namespace {
		class Table {
		public:
			ParamSpec& Add(std::string id, f64 initial, f64 minimum, f64 maximum, ParamUnit unit = ParamUnit::None) {
				ParamSpec& spec = mSpecs.emplace_back();
				spec.key = (ParamKey)(mSpecs.size() - 1);
				spec.id = std::move(id);
				spec.initial = initial;
				spec.minimum = minimum;
				spec.maximum = maximum;
				spec.unit = unit;
				return spec;
			}

			ParamSpec& AddHertz(std::string id, f64 initial, f64 minimum, f64 maximum) {
				ParamSpec& spec = Add(std::move(id), initial, minimum, maximum, ParamUnit::Hertz);
				spec.logarithmic = true;
				return spec;
			}

			ParamSpec& AddChoice(std::string id, u32 initial, std::vector<std::string> choices) {
				ParamSpec& spec = Add(std::move(id), initial, 0.0, (f64)choices.size() - 1.0, ParamUnit::Choice);
				spec.choices = std::move(choices);
				return spec;
			}

			ParamSpec& AddSwitch(std::string id, bool initial) {
				return Add(std::move(id), initial ? 1.0 : 0.0, 0.0, 1.0, ParamUnit::Switch);
			}

			std::vector<ParamSpec> Take() { return std::move(mSpecs); }
		private:
			std::vector<ParamSpec> mSpecs;
		};
	}

	static std::vector<std::string> DivisionNames() {
		return {"8 Bars", "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/32"};
	}

	static constexpr u32 kQuarterDivision = 5;

	static DeviceType MakeBitCrusherType() {
		Table table;
		table.Add("Bits", 24.0, 1.0, 24.0);
		table.Add("Downsample", 1.0, 1.0, 40.0);
		table.Add("Drive dB", 0.0, 0.0, 30.0, ParamUnit::Decibels).label = "Drive";
		return {"BitCrusher", "Bit Crusher", "Lowers bit depth/sample rate", table.Take()};
	}

	static DeviceType MakeAutoSidechainType() {
		Table table;
		table.AddChoice("Mode", autosidechain::Duck, {"Follow", "Duck", "Free"});
		table.AddChoice("Rate", 2, {"1 Bar", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/32"});
		table.Add("Amount", 100.0, 0.0, 100.0, ParamUnit::Percent);
		table.Add("Thresh", -24.0, -60.0, 0.0, ParamUnit::Decibels).label = "Threshold";
		table.Add("Ratio", 4.0, 1.0, 20.0);
		table.Add("Knee", 6.0, 0.0, 24.0);
		table.Add("Depth", -9.0, -48.0, 0.0, ParamUnit::Decibels);
		table.Add("Attack", 5.0, 0.1, 200.0, ParamUnit::Milliseconds);
		table.Add("Hold", 20.0, 0.0, 500.0, ParamUnit::Milliseconds);
		table.Add("Release", 180.0, 5.0, 2000.0, ParamUnit::Milliseconds);
		table.Add("Curve", 0.4, -1.0, 1.0).bipolar = true;
		table.AddHertz("Det HP", 20.0, 20.0, 2000.0).label = "Detector HP";
		table.AddHertz("Det LP", 20000.0, 200.0, 20000.0).label = "Detector LP";
		return {"AutoSidechain", "Auto Sidechain", "Ducks the track when another one plays", table.Take()};
	}

	static DeviceType MakeEQEightType() {
		struct Band {
			u32 type;
			f64 frequency;
			bool on;
		};
		static constexpr Band kDefaults[eqeight::kBands] = {
			{eqeight::LowCut48, 30.0, false},
			{eqeight::LowShelf, 100.0, true},
			{eqeight::Bell, 250.0, true},
			{eqeight::Bell, 500.0, true},
			{eqeight::Bell, 1000.0, true},
			{eqeight::Bell, 2500.0, true},
			{eqeight::HighShelf, 5000.0, true},
			{eqeight::HighCut48, 15000.0, false}};
		Table table;
		for (u32 set = 0; set < eqeight::kSets; ++set) {
			for (u32 band = 0; band < eqeight::kBands; ++band) {
				const std::string suffix = " " + std::to_string(band + 1) + (set == 0 ? "A" : "B");
				table.AddHertz("Freq" + suffix, kDefaults[band].frequency, 10.0, 22000.0);
				table.Add("Gain" + suffix, 0.0, -15.0, 15.0, ParamUnit::Decibels).bipolar = true;
				table.Add("Q" + suffix, 0.71, 0.1, 18.0).logarithmic = true;
				table.AddChoice("Type" + suffix, kDefaults[band].type, {"Low Cut 48 dB", "Low Cut 12 dB", "Low Shelf", "Bell", "Notch", "High Shelf", "High Cut 12 dB", "High Cut 48 dB"});
				table.AddSwitch("On" + suffix, kDefaults[band].on);
			}
		}
		table.AddChoice("Mode", eqeight::Stereo, {"Stereo", "L/R", "M/S"});
		table.AddSwitch("Adapt Q", false);
		table.Add("Scale", 100.0, 0.0, 200.0, ParamUnit::Percent);
		table.Add("Gain", 0.0, -12.0, 12.0, ParamUnit::Decibels).bipolar = true;
		table.AddSwitch("Oversample", false).automatable = false;
		return {"EQEight", "EQ Eight", "8 bands, stereo or split", table.Take()};
	}

	static DeviceType MakePhaserType() {
		Table table;
		table.Add("Poles", 4.0, 1.0, phaser::kMaxPoles, ParamUnit::Count);
		table.AddChoice("Spacing", phaser::Earth, {"Earth", "Space"});
		table.Add("Color", 50.0, 0.0, 100.0, ParamUnit::Percent);
		table.Add("Dry/Wet", 50.0, 0.0, 100.0, ParamUnit::Percent);
		table.AddHertz("Frequency", 1050.0, 40.0, 15000.0);
		table.Add("Feedback", 0.5, 0.0, 0.99);
		table.Add("Env Amount", 0.0, -100.0, 100.0, ParamUnit::Percent).bipolar = true;
		table.Add("Env Attack", 6.0, 0.1, 100.0, ParamUnit::Milliseconds);
		table.Add("Env Release", 200.0, 1.0, 1000.0, ParamUnit::Milliseconds);
		table.Add("LFO Amount", 30.0, 0.0, 100.0, ParamUnit::Percent);
		table.AddChoice("LFO Shape", phaser::Sine, {"Sine", "Triangle", "Saw", "Square", "Random"});
		table.AddChoice("LFO Sync", 0, {"Hz", "Sync"});
		table.AddHertz("LFO Rate", 0.5, 0.01, 30.0);
		table.AddChoice("LFO Division", kQuarterDivision, DivisionNames());
		table.AddChoice("LFO Stereo", phaser::StereoPhase, {"Phase", "Spin"});
		table.Add("LFO Phase", 180.0, 0.0, 360.0, ParamUnit::Degrees);
		table.Add("LFO Spin", 0.0, -100.0, 100.0, ParamUnit::Percent).bipolar = true;
		return {"Phaser", "Phaser", "Sweeping notches with feedback", table.Take()};
	}

	static DeviceType MakeLimiterType() {
		Table table;
		table.Add("Gain", 0.0, 0.0, 24.0, ParamUnit::Decibels);
		table.Add("Ceiling", 0.0, -12.0, 0.0, ParamUnit::Decibels);
		table.Add("Release", 60.0, 1.0, 1000.0, ParamUnit::Milliseconds);
		table.Add("Lookahead", 1.5, 0.0, limiter::kMaxLookaheadMs, ParamUnit::Milliseconds);
		return {"Limiter", "Limiter", "Limits peaks to a ceiling", table.Take()};
	}

	static DeviceType MakeRackType() {
		Table table;
		for (u32 i = 0; i < kMacroCount; ++i)
			table.Add("Macro " + std::to_string(i + 1), 0.0, 0.0, kMacroMaximum);
		return {"Rack", "Audio Effect Rack", "Parallel chains + macros", table.Take()};
	}

	static DeviceType MakeModulatorType() {
		const std::vector<std::string> shapes = {"Sine", "Triangle", "Saw Down", "Saw Up", "Square", "Random"};
		Table table;
		table.AddChoice("Mode", modulator::LFO, {"LFO", "Performer", "Stepper"});
		table.AddChoice("Division", kQuarterDivision, DivisionNames());
		table.Add("Steps", kModulatorSteps, 1.0, kModulatorSteps, ParamUnit::Count);
		table.AddChoice("Shape A", modulator::Sine, shapes);
		table.AddChoice("Shape B", modulator::SawDown, shapes);
		table.AddSwitch("Sync", true);
		table.AddSwitch("Restart", true);
		table.AddHertz("Rate", 1.0, 0.01, 40.0);
		table.Add("XFade", 0.0, 0.0, 100.0, ParamUnit::Percent);
		table.Add("Depth", 100.0, 0.0, 100.0, ParamUnit::Percent);
		table.Add("Offset", 0.0, 0.0, 100.0, ParamUnit::Percent);
		table.Add("Glide", 0.0, 0.0, 1000.0, ParamUnit::Milliseconds);
		table.Add("Phase", 0.0, 0.0, 360.0, ParamUnit::Degrees);
		table.Add("Attack", 0.0, 0.0, 2000.0, ParamUnit::Milliseconds);
		table.Add("Decay", 500.0, 1.0, 5000.0, ParamUnit::Milliseconds);
		table.Add("Env", 0.0, 0.0, 100.0, ParamUnit::Percent);
		return {"Modulator", "Modulator", "LFO/step patterns for other controls", table.Take()};
	}

	static DeviceType MakeAnalyzerType() {
		return {"Analyzer", "Analyzer", "Spectrum/stereo image/loudness/scope", {}};
	}

	const std::vector<DeviceType>& GetDeviceTypes() {
		static const std::vector<DeviceType> types = {
			MakeBitCrusherType(),
			MakeAutoSidechainType(),
			MakeEQEightType(),
			MakePhaserType(),
			MakeLimiterType(),
			MakeRackType(),
			MakeModulatorType(),
			MakeAnalyzerType()};
		return types;
	}

	const DeviceType* FindDeviceType(std::string_view id) {
		const std::vector<DeviceType>& types = GetDeviceTypes();
		const auto found = std::find_if(types.begin(), types.end(), [&](const DeviceType& type) { return type.id == id; });
		return found != types.end() ? &*found : nullptr;
	}

	const ParamSpec* FindParam(const DeviceType& type, std::string_view id) {
		const auto found = std::find_if(type.params.begin(), type.params.end(), [&](const ParamSpec& spec) { return spec.id == id; });
		return found != type.params.end() ? &*found : nullptr;
	}

	Ref<Chain> MakeChain(std::string name) {
		auto chain = std::make_shared<Chain>();
		chain->id = ChainID::New();
		chain->name = std::move(name);
		return chain;
	}

	static Modulator MakeModulatorPattern(DeviceID device) {
		Modulator modulator;
		modulator.seed = (u32)(device.value * 0x9E3779B97F4A7C15ull >> 32);
		for (u32 step = 0; step < kModulatorSteps; ++step) {
			const f32 position = (f32)step / (kModulatorSteps - 1);
			modulator.lanes[0].levels[step] = position;
			modulator.lanes[1].levels[step] = 1.0f - position;
			for (ModulatorLane& lane : modulator.lanes)
				lane.heights[step] = 1.0f;
			modulator.lanes[0].curves[step] = modulator::RampDown;
			modulator.lanes[1].curves[step] = modulator::Hump;
		}
		return modulator;
	}

	Ref<Device> MakeDevice(std::string_view typeID) {
		const DeviceType& type = *FindDeviceType(typeID);
		auto device = std::make_shared<Device>();
		device->id = DeviceID::New();
		device->type = type.id;
		for (const ParamSpec& spec : type.params)
			device->values.push_back(spec.initial);
		if (type.id == "Rack")
			device->extra.emplace<Rack>().chains.push_back(MakeChain("Chain"));
		else if (type.id == "Modulator")
			device->extra = MakeModulatorPattern(device->id);
		else if (type.id == "AutoSidechain")
			device->extra = Sidechain();
		return device;
	}

	Ref<Device> MakePluginDevice(PluginRef ref) {
		auto device = std::make_shared<Device>();
		device->id = DeviceID::New();
		device->extra.emplace<Plugin>().ref = std::move(ref);
		return device;
	}

	std::string GetDeviceTitle(const Device& device) {
		if (!device.name.empty())
			return device.name;
		if (const Plugin* plugin = device.GetPlugin())
			return plugin->ref.name.empty() ? PathText(TextPath(plugin->ref.path).stem()) : plugin->ref.name;
		const DeviceType* type = FindDeviceType(device.type);
		if (!type)
			return device.type;
		if (device.GetModulator())
			return params::Format(type->params[modulator::Mode], device.values[modulator::Mode]);
		return type->title;
	}
}
