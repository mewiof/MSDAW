#pragma once

#include "Base/ID.h"
#include "Base/Types.h"
#include "Model/Curve.h"

#include <string>
#include <string_view>
#include <vector>

namespace daw {
	struct ParamRef {
		OwnerID owner;
		ParamKey key = kUnresolvedParam;
		std::string name;

		bool operator==(const ParamRef& other) const { return owner == other.owner && key == other.key; }
	};

	enum class ParamUnit : u8 {
		None,
		Percent,
		Decibels,
		Hertz,
		Milliseconds,
		Degrees,
		Count,
		Choice,
		Switch
	};

	struct ParamSpec {
		ParamKey key = 0;
		// save format, never rename
		std::string id;
		std::string label;
		f64 minimum = 0.0;
		f64 maximum = 1.0;
		f64 initial = 0.0;
		ParamUnit unit = ParamUnit::None;
		bool logarithmic = false;
		bool bipolar = false;
		bool automatable = true;
		std::vector<std::string> choices;

		const std::string& GetLabel() const { return label.empty() ? id : label; }
		bool IsStepped() const { return unit == ParamUnit::Count || unit == ParamUnit::Choice || unit == ParamUnit::Switch; }
	};

	namespace params {
		f64 Clamp(const ParamSpec& spec, f64 value);

		f64 ToPosition(const ParamSpec& spec, f64 value);
		f64 FromPosition(const ParamSpec& spec, f64 position);

		f64 FillOrigin(const ParamSpec& spec);

		std::string Format(const ParamSpec& spec, f64 value);
		bool Parse(const ParamSpec& spec, std::string_view text, f64& out);
	}

	enum class MixerParam : ParamKey {
		Volume,
		Pan,
		BPM
	};

	inline constexpr f64 kMinVolumeDb = -60.0;
	inline constexpr f64 kMaxVolumeDb = 6.0;
	inline constexpr f64 kMinBPM = 20.0;
	inline constexpr f64 kMaxBPM = 300.0;

	const ParamSpec& GetMixerSpec(MixerParam param);
}
