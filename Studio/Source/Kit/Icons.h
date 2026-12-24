#pragma once

#include "Kit/IconShapes.h"
#include "Kit/Theme.h"

#include <array>

namespace daw {
	class Icons {
	public:
		Icons() = default;
		~Icons();
		Icons(const Icons&) = delete;
		Icons& operator=(const Icons&) = delete;

		Handle<VectorAsset> Get(Icon icon);
	private:
		std::array<VectorAsset*, (usize)Icon::Count> mAssets{};
	};
}
