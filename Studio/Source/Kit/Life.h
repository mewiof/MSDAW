#pragma once

#include <memory>
#include <utility>

namespace daw {
	class Life {
	public:
		Life() = default;
		// a copy has a separate lifetime
		Life(const Life&) {}
		Life& operator=(const Life&) { return *this; }

		template <typename Function>
		auto Guard(Function function) const {
			return [alive = std::weak_ptr<char>(mToken), function = std::move(function)](auto&&... arguments) {
				if (!alive.expired())
					function(std::forward<decltype(arguments)>(arguments)...);
			};
		}
	private:
		std::shared_ptr<char> mToken = std::make_shared<char>();
	};
}
