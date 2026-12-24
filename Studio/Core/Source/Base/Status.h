#pragma once

#include <string>
#include <utility>

namespace daw {
	struct Status {
		bool ok = true;
		std::string message;

		static Status Error(std::string message) { return {false, std::move(message)}; }
		explicit operator bool() const { return ok; }
	};
}
