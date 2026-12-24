#include "Kit/Icons.h"

#include <format>

namespace daw {
	Icons::~Icons() {
		for (VectorAsset* asset : mAssets)
			Delete(asset);
	}

	Handle<VectorAsset> Icons::Get(Icon icon) {
		if (icon == Icon::None)
			return {};
		VectorAsset*& asset = mAssets[(usize)icon];
		if (!asset) {
			asset = New<VectorAsset>(MemTag::UI);
			const std::string svg = std::format("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 {0} {0}\"><path fill=\"currentColor\" d=\"{1}\"/></svg>", kIconBox, GetIconPath(icon));
			str error;
			if (!asset->ParseSvg(svg, error))
				SLT_LOG_ERROR("MSDAW", "icon {}: {}", (u32)icon, error);
		}
		return Handle<VectorAsset>(asset);
	}
}
