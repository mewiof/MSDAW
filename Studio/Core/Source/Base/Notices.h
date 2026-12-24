#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace daw {
	struct Notice {
		std::string name;
		std::string version;
		std::string license;
		std::string role;
		std::string text;
	};

	std::vector<Notice> SplitNotices(std::string_view file);
}
