#pragma once

#include <span>
#include <string_view>

namespace daw {
	struct OwnNotice {
		const char* name = "";
		const char* url = "";
		const char* license = "";
		const char* role = "";
		const char* text = "";
	};
	std::span<const OwnNotice> GetOwnNotices();

	std::string_view GetEngineNotices();
}
