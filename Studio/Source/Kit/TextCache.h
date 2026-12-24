#pragma once

#include "Kit/Theme.h"

#include <string>
#include <string_view>
#include <unordered_map>

namespace daw {
	struct TextLook {
		f32 size = theme::kFontBody;
		Paint paint = theme::kText;
		u16 weight = 400;
	};

	class TextCache {
	public:
		explicit TextCache(ui::Context& context) : mContext(context) {}

		const ui::ShapedRun* Get(std::string_view text, f32 size, u16 weight, f32 width = 0.0f);
		Vec2 Measure(std::string_view text, f32 size, u16 weight);

		void Update();
	private:
		static constexpr u32 kKeep = 240;

		struct Entry {
			ui::ShapedRun run;
			u32 used = 0;
		};
		std::string& MakeKey(std::string_view text, f32 size, u16 weight, f32 width);

		ui::Context& mContext;
		std::unordered_map<std::string, Entry> mEntries;
		std::string mKey;
		u32 mFrame = 0;
		u32 mGeneration = 0;
	};
}
