#pragma once

#include "Base/ID.h"
#include "Base/Types.h"
#include "Model/Color.h"
#include "Model/Curve.h"
#include "Model/Param.h"

#include <array>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace daw {
	struct Device;

	struct Mixer {
		f64 volumeDb = 0.0;
		f64 pan = 0.0;
		bool mute = false;
		bool solo = false;

		bool operator==(const Mixer&) const = default;
	};

	struct Sidechain {
		TrackID source;
		std::string sourceName;
	};

	enum class PluginFormat : u8 {
		VST2,
		VST3
	};

	struct PluginRef {
		PluginFormat format = PluginFormat::VST3;
		std::string path;
		std::string classID;
		std::string name;
		bool instrument = false;

		bool operator==(const PluginRef&) const = default;
	};

	struct PluginState {
		std::vector<u8> data;
		std::vector<u8> controller;
		bool program = false;
	};

	// mutable, shared by all versions of a device
	struct PluginStateCell {
		Ref<PluginState> latest;
	};

	struct PluginParamValue {
		ParamKey key = 0;
		f64 value = 0.0;
	};

	enum class EditorScaling : u8 {
		Default,
		Native,
		Scaled
	};

	struct Plugin {
		PluginRef ref;
		std::shared_ptr<PluginStateCell> state = std::make_shared<PluginStateCell>();
		std::vector<PluginParamValue> values;
		std::vector<ParamKey> panel;
		bool makesNotes = false;
		Sidechain sidechain;
		EditorScaling scaling = EditorScaling::Default;

		std::vector<u32> legacyPanel;
		std::vector<std::pair<u32, f64>> legacyValues;
	};

	inline constexpr u32 kMacroCount = 16;
	inline constexpr f64 kMacroMaximum = 127.0;
	inline constexpr u32 kMaxRackDepth = 4;

	struct Macro {
		std::string title;
		Color color;

		bool operator==(const Macro&) const = default;
	};

	struct Mapping {
		u32 macro = 0;
		ParamRef target;
		f64 minimum = 0.0;
		f64 maximum = 1.0;
	};

	struct Chain {
		ChainID id;
		std::string name;
		Color color;
		Mixer mixer;
		std::vector<Ref<Curve>> curves;
		std::vector<Ref<Device>> devices;
	};

	struct Rack {
		Color color;
		std::array<Macro, kMacroCount> macros;
		u32 macroCount = 8;
		std::vector<Mapping> mappings;
		std::vector<Ref<Chain>> chains;
	};

	inline constexpr u32 kModulatorSteps = 16;

	struct ModulatorLane {
		std::array<f32, kModulatorSteps> levels{};
		std::array<f32, kModulatorSteps> heights{};
		std::array<u8, kModulatorSteps> curves{};

		bool operator==(const ModulatorLane&) const = default;
	};

	struct ModulatorTarget {
		ParamRef param;
		f64 minimum = 0.0;
		f64 maximum = 1.0;
		bool enabled = true;
	};

	struct Modulator {
		std::array<ModulatorLane, 2> lanes;
		u32 seed = 1;
		std::vector<ModulatorTarget> targets;
	};

	struct Device {
		DeviceID id;
		std::string type;
		std::string name;
		bool enabled = true;
		std::vector<f64> values;
		std::vector<Ref<Curve>> curves;
		std::variant<std::monostate, Plugin, Rack, Modulator, Sidechain> extra;

		const Plugin* GetPlugin() const { return std::get_if<Plugin>(&extra); }
		Plugin* GetPlugin() { return std::get_if<Plugin>(&extra); }
		const Rack* GetRack() const { return std::get_if<Rack>(&extra); }
		Rack* GetRack() { return std::get_if<Rack>(&extra); }
		const Modulator* GetModulator() const { return std::get_if<Modulator>(&extra); }
		Modulator* GetModulator() { return std::get_if<Modulator>(&extra); }
		const Sidechain* GetSidechain() const { return GetPlugin() ? &GetPlugin()->sidechain : std::get_if<Sidechain>(&extra); }
		Sidechain* GetSidechain() { return GetPlugin() ? &GetPlugin()->sidechain : std::get_if<Sidechain>(&extra); }
	};
}
