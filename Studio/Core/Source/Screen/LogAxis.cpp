#include "Screen/LogAxis.h"

#include <format>

namespace daw::screen {
	std::vector<AxisTick> GetTicks(const LogAxis& axis) {
		std::vector<AxisTick> ticks;
		for (f64 decade = std::pow(10.0, std::floor(std::log10(axis.low))); decade <= axis.high; decade *= 10.0) {
			for (u32 step = 1; step < 10; ++step) {
				const f64 value = decade * step;
				if (value >= axis.low * 0.9999 && value <= axis.high * 1.0001)
					ticks.push_back({value, step == 1});
			}
		}
		return ticks;
	}

	std::string FormatTick(f64 value) {
		return value >= 999.5 ? std::format("{:g}k", value / 1000.0) : std::format("{:g}", value);
	}
}
