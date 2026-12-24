#pragma once

#include "Base/Types.h"
#include "Host/PluginInstance.h"

#include <memory>
#include <span>
#include <string>

namespace daw::console {
	using Arguments = std::span<const std::string>;

	inline constexpr f64 kSampleRate = 48000.0;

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
