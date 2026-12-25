#pragma once

#include "Base/Types.h"

#include <string>
#include <vector>

namespace daw {
	// without argv[0]
	std::vector<std::string> GetProcessArguments();

	u32 GetProcessNumber();
	// same program only (numbers get reused)
	bool IsProcessRunning(u32 number);
	// 0 if there is no such process
	u64 GetProcessStart(u32 number);
}
