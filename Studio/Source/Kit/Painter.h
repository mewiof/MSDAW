#pragma once

#include "Kit/Icons.h"
#include "Kit/TextCache.h"

#include <span>
#include <string_view>
#include <vector>

namespace daw {
	enum class Align : u8 {
		Start,
		Center,
		End
	};

	class Painter {
	public:
		Painter(ui::PaintScope& scope, TextCache& texts, Icons& icons, const ui::Rect& box, f32 scale);

		f32 GetWidth() const { return mBox.w / mScale; }
		f32 GetHeight() const { return mBox.h / mScale; }
		ui::Rect GetArea() const { return {0.0f, 0.0f, GetWidth(), GetHeight()}; }
		f32 GetScale() const { return mScale; }
		f32 GetPixel() const { return 1.0f / mScale; }

		void PushClip(const ui::Rect& rect);
		void PopClip() { mClips.pop_back(); }
		bool IsVisible(const ui::Rect& rect) const;
		ui::Rect GetClip() const;

		void Fill(const ui::Rect& rect, Paint paint, f32 radius = 0.0f);
		void Frame(const ui::Rect& rect, Paint paint, f32 width = 1.0f, f32 radius = 0.0f);
		void Disc(f32 x, f32 y, f32 radius, Paint paint);
		void Ring(f32 x, f32 y, f32 radius, f32 width, Paint paint);
		void Column(f32 x, f32 width, f32 top, f32 bottom, Paint paint);

		void Vertical(f32 x, f32 top, f32 bottom, Paint paint);
		void Horizontal(f32 y, f32 left, f32 right, Paint paint);
		void Line(Vec2 from, Vec2 to, f32 width, Paint paint);
		// opaque paints only (pieces overlap at the points)
		void Lines(std::span<const Vec2> points, f32 width, Paint paint);
		void Arc(f32 x, f32 y, f32 radius, f32 from, f32 to, f32 width, Paint paint);
		void Dashes(f32 y, f32 left, f32 right, f32 dash, f32 gap, f32 width, Paint paint);

		void Text(const ui::Rect& rect, std::string_view text, const TextLook& look, Align align = Align::Start);
		Vec2 Measure(std::string_view text, const TextLook& look);
		void Icon(::daw::Icon icon, f32 x, f32 y, f32 size, Paint paint);
	private:
		ui::Rect ToScreen(const ui::Rect& rect) const { return {mBox.x + rect.x * mScale, mBox.y + rect.y * mScale, rect.w * mScale, rect.h * mScale}; }
		Vec2 ToScreen(Vec2 point) const { return Vec2(mBox.x + point.x * mScale, mBox.y + point.y * mScale); }
		void Emit(const ui::Rect& rect, Paint paint, f32 radius);
		void EmitTexture(const ui::Rect& rect, RHI::TextureHandle texture, const ui::Rect& uv, Paint paint, ui::SamplerKind sampler, ui::TexelEncoding encoding);
		bool CutLine(Vec2& from, Vec2& to, f32 margin) const;

		ui::PaintScope& mScope;
		TextCache& mTexts;
		Icons& mIcons;
		ui::Rect mBox;
		f32 mScale;
		std::vector<ui::Rect> mClips;
	};
}
