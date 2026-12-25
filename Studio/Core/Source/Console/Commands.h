#pragma once

#include "Base/Types.h"
#include "Host/PluginInstance.h"

#include <charconv>
#include <cmath>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace daw::console {
	using Arguments = std::span<const std::string>;

	inline constexpr f64 kSampleRate = 48000.0;
	inline constexpr int kWrongUsage = 2;

	template <typename T>
	std::optional<T> ReadNumber(const std::string& text) {
		T value = {};
		const char* end = text.data() + text.size();
		const bool whole = std::from_chars(text.data(), end, value) == std::from_chars_result{end, std::errc()};
		return whole && std::isfinite((f64)value) ? std::optional(value) : std::nullopt;
	}

	int Render(Arguments arguments);
	int Serve(Arguments arguments);

	int ListParams(Arguments arguments);
	int Sweep(Arguments arguments);
	int WriteState(Arguments arguments);
	int ListClasses(Arguments arguments);
	int Probe(Arguments arguments);
	int Bake(Arguments arguments);
	int ScanWorker(Arguments arguments);
}
