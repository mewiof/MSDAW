#pragma once

#include "Base/Types.h"

#include <string>
#include <vector>

namespace daw {
	// without argv[0]
	std::vector<std::string> GetProcessArguments();

	u32 GetProcessNumber();
	bool IsProcessRunning(u32 number);
}
