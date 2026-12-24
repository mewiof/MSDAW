#include "Kit/TextCache.h"

namespace daw {
	const ui::ShapedRun* TextCache::Get(std::string_view text, f32 size, u16 weight, f32 width) {
		ui::IFontSystem* fonts = mContext.GetFontSystem();
		if (text.empty() || !fonts)
			return nullptr;
		if (fonts->GetAtlasGeneration() != mGeneration) {
			mGeneration = fonts->GetAtlasGeneration();
			mEntries.clear();
		}
		const auto [at, isNew] = mEntries.try_emplace(MakeKey(text, size, weight, width));
		Entry& entry = at->second;
		entry.used = mFrame;
		if (isNew) {
			ui::TextQuery query;
			query.font = UISystem::GetDefaultFont();
			query.sizePx = size;
			query.utf8 = text;
			query.fontWeight = weight;
			query.wrapWidth = width;
			query.overflow = width > 0.0f ? ui::TextOverflow::Ellipsis : ui::TextOverflow::Clip;
			if (!fonts->ShapeText(query, entry.run)) {
				mEntries.erase(at);
				return nullptr;
			}
		}
		return &entry.run;
	}

	Vec2 TextCache::Measure(std::string_view text, f32 size, u16 weight) {
		const ui::ShapedRun* run = Get(text, size, weight);
		return run ? run->extent : Vec2(0.0f, 0.0f);
	}

	void TextCache::Update() {
		++mFrame;
		if (mFrame % kKeep == 0)
			std::erase_if(mEntries, [&](const auto& item) { return mFrame - item.second.used > kKeep; });
	}

	std::string& TextCache::MakeKey(std::string_view text, f32 size, u16 weight, f32 width) {
		struct Look {
			f32 size;
			f32 width;
			u32 weight;
		} look{size, width, weight};
		mKey.assign((const char*)&look, sizeof(look));
		mKey += text;
		return mKey;
	}
}
