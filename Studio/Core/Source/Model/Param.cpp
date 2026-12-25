#include "Model/Param.h"

#include "Base/Text.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <optional>

namespace daw {
	namespace params {
		f64 Clamp(const ParamSpec& spec, f64 value) {
			if (!std::isfinite(value))
				return spec.initial;
			value = std::clamp(value, spec.minimum, spec.maximum);
			return spec.IsStepped() ? std::round(value) : value;
		}

		static bool IsLogarithmic(const ParamSpec& spec) {
			return spec.logarithmic && spec.minimum > 0.0;
		}

		f64 ToPosition(const ParamSpec& spec, f64 value) {
			if (spec.maximum <= spec.minimum)
				return 0.0;
			const f64 position = IsLogarithmic(spec)
									 ? std::log(std::max(value, spec.minimum) / spec.minimum) / std::log(spec.maximum / spec.minimum)
									 : (value - spec.minimum) / (spec.maximum - spec.minimum);
			return std::clamp(position, 0.0, 1.0);
		}

		f64 FromPosition(const ParamSpec& spec, f64 position) {
			position = std::clamp(position, 0.0, 1.0);
			const f64 value = IsLogarithmic(spec)
								  ? spec.minimum * std::pow(spec.maximum / spec.minimum, position)
								  : spec.minimum + position * (spec.maximum - spec.minimum);
			const f64 size = IsLogarithmic(spec) ? value : spec.maximum - spec.minimum;
			if (size <= 0.0)
				return Clamp(spec, value);
			const f64 scale = std::pow(10.0, 4.0 - std::floor(std::log10(size)));
			// + 0.0 turns -0 into 0
			return Clamp(spec, std::round(value * scale) / scale + 0.0);
		}

		f64 FillOrigin(const ParamSpec& spec) {
			return spec.bipolar ? ToPosition(spec, 0.0) : 0.0;
		}

		static std::string FormatNumber(f64 value, i32 decimals, bool sign = false) {
			std::string text = std::format("{:+.{}f}", value, decimals);
			if (text.find_first_of("123456789") == std::string::npos)
				text.front() = '+';
			return sign || text.front() == '-' ? text : text.substr(1);
		}

		std::string Format(const ParamSpec& spec, f64 value) {
			switch (spec.unit) {
			case ParamUnit::Percent:
				return FormatNumber(value, 0) + "%";
			case ParamUnit::Decibels:
				return value > -70.0 ? FormatNumber(value, 1, true) + " dB" : "-inf dB";
			case ParamUnit::Hertz:
				if (value >= 999.95)
					return FormatNumber(value / 1000.0, 2) + " kHz";
				return FormatNumber(value, value >= 9.995 ? 1 : 2) + " Hz";
			case ParamUnit::Milliseconds:
				return FormatNumber(value, value >= 99.95 ? 0 : value >= 9.995 ? 1 : 2) + " ms";
			case ParamUnit::Degrees:
				return FormatNumber(value, 0) + "\u00b0";
			case ParamUnit::Count:
				return FormatNumber(value, 0);
			case ParamUnit::Choice: {
				const usize index = (usize)std::max(0.0, std::round(value));
				return index < spec.choices.size() ? spec.choices[index] : std::string();
			}
			case ParamUnit::Switch:
				return value > 0.5 ? "On" : "Off";
			case ParamUnit::None:
				break;
			}
			return FormatNumber(value, 2);
		}

		static std::optional<f64> FindFactor(ParamUnit unit, std::string_view text) {
			struct Suffix {
				ParamUnit unit;
				std::string_view text;
				f64 factor;
			};
			static constexpr Suffix kSuffixes[] = {
				{ParamUnit::Percent, "%", 1.0},
				{ParamUnit::Decibels, "dB", 1.0},
				{ParamUnit::Hertz, "Hz", 1.0},
				{ParamUnit::Hertz, "kHz", 1000.0},
				{ParamUnit::Hertz, "k", 1000.0},
				{ParamUnit::Milliseconds, "ms", 1.0},
				{ParamUnit::Milliseconds, "s", 1000.0},
				{ParamUnit::Milliseconds, "sec", 1000.0},
				{ParamUnit::Degrees, "\u00b0", 1.0},
				{ParamUnit::Degrees, "deg", 1.0}};
			const auto found = std::ranges::find_if(kSuffixes, [&](const Suffix& suffix) { return suffix.unit == unit && EqualsNoCase(suffix.text, text); });
			if (found != std::end(kSuffixes))
				return found->factor;
			// views add text to plain numbers ("3 st")
			return text.empty() || unit == ParamUnit::None || unit == ParamUnit::Count ? std::optional(1.0) : std::nullopt;
		}

		bool Parse(const ParamSpec& spec, std::string_view text, f64& out) {
			text = Trim(text);
			if (spec.unit == ParamUnit::Choice) {
				for (usize i = 0; i < spec.choices.size(); ++i) {
					if (EqualsNoCase(spec.choices[i], text)) {
						out = (f64)i;
						return true;
					}
				}
			}
			if (spec.unit == ParamUnit::Switch && (EqualsNoCase(text, "on") || EqualsNoCase(text, "off"))) {
				out = EqualsNoCase(text, "on") ? 1.0 : 0.0;
				return true;
			}
			if (spec.unit == ParamUnit::Decibels && ContainsNoCase(text, "-inf")) {
				out = spec.minimum;
				return true;
			}
			std::string number(text);
			std::replace(number.begin(), number.end(), ',', '.');
			const char* begin = number.data() + (number.starts_with('+') ? 1 : 0);
			const char* end = number.data() + number.size();
			f64 value = 0.0;
			const std::from_chars_result result = std::from_chars(begin, end, value);
			if (result.ec != std::errc() || !std::isfinite(value))
				return false;
			// 1,000 = 1000 or 1
			if (const usize comma = text.find(','); comma != std::string_view::npos && result.ptr == number.data() + comma + 4 && std::abs(value) >= 1.0)
				return false;
			const std::optional<f64> factor = FindFactor(spec.unit, Trim({result.ptr, (usize)(end - result.ptr)}));
			if (!factor)
				return false;
			out = Clamp(spec, value * *factor);
			return true;
		}
	}

	static ParamSpec MakeMixerSpec(MixerParam param, std::string id, f64 initial, f64 minimum, f64 maximum) {
		ParamSpec spec;
		spec.key = (ParamKey)param;
		spec.id = std::move(id);
		spec.initial = initial;
		spec.minimum = minimum;
		spec.maximum = maximum;
		return spec;
	}

	const ParamSpec& GetMixerSpec(MixerParam param) {
		static const std::array<ParamSpec, 3> specs = [] {
			std::array<ParamSpec, 3> table = {
				MakeMixerSpec(MixerParam::Volume, "Volume", 0.0, kMinVolumeDb, kMaxVolumeDb),
				MakeMixerSpec(MixerParam::Pan, "Pan", 0.0, -1.0, 1.0),
				MakeMixerSpec(MixerParam::BPM, "BPM", 120.0, kMinBPM, kMaxBPM)};
			table[(usize)MixerParam::Volume].unit = ParamUnit::Decibels;
			table[(usize)MixerParam::Pan].bipolar = true;
			return table;
		}();
		return specs[(usize)param];
	}
}
