#include "Kit/Painter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace daw {
	Painter::Painter(ui::PaintScope& scope, TextCache& texts, Icons& icons, const ui::Rect& box, f32 scale) : mScope(scope), mTexts(texts), mIcons(icons), mBox(box), mScale(scale) {
		mClips.push_back(box);
	}

	void Painter::PushClip(const ui::Rect& rect) {
		mClips.push_back(ui::RectIntersect(mClips.back(), ui::SnapRectToPixels(ToScreen(rect))));
	}

	bool Painter::IsVisible(const ui::Rect& rect) const {
		const ui::Rect inside = ui::RectIntersect(mClips.back(), ToScreen(rect));
		return inside.w > 0.0f && inside.h > 0.0f;
	}

	ui::Rect Painter::GetClip() const {
		const ui::Rect& clip = mClips.back();
		return {(clip.x - mBox.x) / mScale, (clip.y - mBox.y) / mScale, clip.w / mScale, clip.h / mScale};
	}

	void Painter::Emit(const ui::Rect& rect, Paint paint, f32 radius) {
		const ui::Rect inside = ui::RectIntersect(mClips.back(), rect);
		if (inside.w <= 0.0f || inside.h <= 0.0f || paint.a <= 0.0f)
			return;
		const bool left = inside.x <= rect.x;
		const bool top = inside.y <= rect.y;
		const bool right = inside.x + inside.w >= rect.x + rect.w;
		const bool bottom = inside.y + inside.h >= rect.y + rect.h;
		const auto corner = [radius](bool horizontal, bool vertical) { return horizontal && vertical ? radius : 0.0f; };
		mScope.EmitQuad(inside, paint, {corner(left, top), corner(right, top), corner(right, bottom), corner(left, bottom)});
	}

	void Painter::Fill(const ui::Rect& rect, Paint paint, f32 radius) {
		Emit(ui::SnapRectToPixels(ToScreen(rect)), paint, radius * mScale);
	}

	void Painter::Frame(const ui::Rect& rect, Paint paint, f32 width, f32 radius) {
		const ui::Rect outer = ui::SnapRectToPixels(ToScreen(rect));
		const f32 edge = std::max(1.0f, std::round(width * mScale));
		const ui::Rect& clip = mClips.back();
		const bool whole = outer.x >= clip.x && outer.y >= clip.y && outer.x + outer.w <= clip.x + clip.w && outer.y + outer.h <= clip.y + clip.h;
		if (whole && radius > 0.0f) {
			mScope.EmitRing(outer, ui::Edges::All(edge), paint, ui::Radii::All(radius * mScale));
			return;
		}
		Emit({outer.x, outer.y, outer.w, edge}, paint, 0.0f);
		Emit({outer.x, outer.y + outer.h - edge, outer.w, edge}, paint, 0.0f);
		Emit({outer.x, outer.y + edge, edge, outer.h - 2.0f * edge}, paint, 0.0f);
		Emit({outer.x + outer.w - edge, outer.y + edge, edge, outer.h - 2.0f * edge}, paint, 0.0f);
	}

	void Painter::Disc(f32 x, f32 y, f32 radius, Paint paint) {
		if (!IsVisible({x - radius, y - radius, radius * 2.0f, radius * 2.0f}))
			return;
		mScope.SetSnapToPixels(false);
		mScope.EmitQuad(ToScreen(ui::Rect{x - radius, y - radius, radius * 2.0f, radius * 2.0f}), paint, ui::Radii::All(radius * mScale));
		mScope.SetSnapToPixels(true);
	}

	void Painter::Ring(f32 x, f32 y, f32 radius, f32 width, Paint paint) {
		const f32 outer = radius + width * 0.5f;
		if (!IsVisible({x - outer, y - outer, outer * 2.0f, outer * 2.0f}))
			return;
		mScope.SetSnapToPixels(false);
		mScope.EmitRing(ToScreen(ui::Rect{x - outer, y - outer, outer * 2.0f, outer * 2.0f}), ui::Edges::All(width * mScale), paint, ui::Radii::All(outer * mScale));
		mScope.SetSnapToPixels(true);
	}

	void Painter::Column(f32 x, f32 width, f32 top, f32 bottom, Paint paint) {
		const ui::Rect inside = ui::RectIntersect(mClips.back(), ToScreen(ui::Rect{x, std::min(top, bottom), width, std::abs(bottom - top)}));
		if (inside.w <= 0.0f || inside.h <= 0.0f)
			return;
		mScope.SetSnapToPixels(false);
		mScope.EmitQuad(inside, paint);
		mScope.SetSnapToPixels(true);
	}

	void Painter::Vertical(f32 x, f32 top, f32 bottom, Paint paint) {
		const f32 thin = std::max(1.0f, std::floor(mScale));
		const f32 from = ui::SnapToPixel(mBox.y + top * mScale);
		Emit({ui::SnapToPixel(mBox.x + x * mScale), from, thin, ui::SnapToPixel(mBox.y + bottom * mScale) - from}, paint, 0.0f);
	}

	void Painter::Horizontal(f32 y, f32 left, f32 right, Paint paint) {
		const f32 thin = std::max(1.0f, std::floor(mScale));
		const f32 from = ui::SnapToPixel(mBox.x + left * mScale);
		Emit({from, ui::SnapToPixel(mBox.y + y * mScale), ui::SnapToPixel(mBox.x + right * mScale) - from, thin}, paint, 0.0f);
	}

	bool Painter::CutLine(Vec2& from, Vec2& to, f32 margin) const {
		const ui::Rect& clip = mClips.back();
		const f32 dx = to.x - from.x;
		const f32 dy = to.y - from.y;
		f32 enter = 0.0f;
		f32 leave = 1.0f;
		const auto cut = [&](f32 direction, f32 distance) {
			if (direction == 0.0f)
				return distance >= 0.0f;
			const f32 at = distance / direction;
			if (direction < 0.0f)
				enter = std::max(enter, at);
			else
				leave = std::min(leave, at);
			return enter <= leave;
		};
		if (!cut(-dx, from.x - (clip.x - margin)) || !cut(dx, clip.x + clip.w + margin - from.x) || !cut(-dy, from.y - (clip.y - margin)) || !cut(dy, clip.y + clip.h + margin - from.y))
			return false;
		const Vec2 start = from;
		from = Vec2(start.x + dx * enter, start.y + dy * enter);
		to = Vec2(start.x + dx * leave, start.y + dy * leave);
		return true;
	}

	void Painter::Line(Vec2 from, Vec2 to, f32 width, Paint paint) {
		Vec2 a = ToScreen(from);
		Vec2 b = ToScreen(to);
		if (CutLine(a, b, 0.0f))
			mScope.EmitLine(a, b, std::max(1.0f, width * mScale), paint, ui::LineCap::Round);
	}

	void Painter::Lines(std::span<const Vec2> points, f32 width, Paint paint) {
		for (usize i = 0; i + 1 < points.size(); ++i)
			Line(points[i], points[i + 1], width, paint);
	}

	void Painter::Arc(f32 x, f32 y, f32 radius, f32 from, f32 to, f32 width, Paint paint) {
		const u32 steps = std::max(2u, (u32)std::ceil(std::abs(to - from) * 44.0f));
		const auto at = [&](u32 step) {
			const f32 angle = (from + (to - from) * (f32)step / (f32)steps) * 2.0f * std::numbers::pi_v<f32>;
			return Vec2(x + std::cos(angle) * radius, y + std::sin(angle) * radius);
		};
		for (u32 i = 0; i < steps; ++i)
			Line(at(i), at(i + 1), width, paint);
	}

	void Painter::Dashes(f32 y, f32 left, f32 right, f32 dash, f32 gap, f32 width, Paint paint) {
		for (f32 x = left; x < right; x += dash + gap)
			Fill({x, y - width * 0.5f, std::min(dash, right - x), width}, paint);
	}

	void Painter::EmitTexture(const ui::Rect& rect, RHI::TextureHandle texture, const ui::Rect& uv, Paint paint, ui::SamplerKind sampler, ui::TexelEncoding encoding) {
		const ui::Rect inside = ui::RectIntersect(mClips.back(), rect);
		if (inside.w <= 0.0f || inside.h <= 0.0f)
			return;
		const ui::Rect part{uv.x + uv.w * (inside.x - rect.x) / rect.w, uv.y + uv.h * (inside.y - rect.y) / rect.h, uv.w * inside.w / rect.w, uv.h * inside.h / rect.h};
		mScope.EmitTexturedQuad(inside, texture, part, paint, sampler, {}, encoding);
	}

	void Painter::Text(const ui::Rect& rect, std::string_view text, const TextLook& look, Align align) {
		if (text.empty() || rect.w <= 0.0f || !IsVisible(rect))
			return;
		const ui::Rect box = ToScreen(rect);
		const ui::ShapedRun* run = mTexts.Get(text, look.size * mScale, look.weight);
		const bool cut = run && run->extent.x > box.w + 0.5f && box.w < look.size * mScale * 2.5f;
		if (run && run->extent.x > box.w + 0.5f && !cut)
			run = mTexts.Get(text, look.size * mScale, look.weight, std::floor(box.w));
		if (!run)
			return;
		if (cut)
			PushClip(rect);
		const f32 room = std::max(box.w - run->extent.x, 0.0f);
		const f32 x = std::round(box.x + (align == Align::Start ? 0.0f : align == Align::Center ? room * 0.5f : room));
		const f32 y = std::round(box.y + (box.h - run->extent.y) * 0.5f);
		for (const ui::ShapedGlyph& glyph : run->glyphs)
			EmitTexture({x + glyph.rect.x, y + glyph.rect.y, glyph.rect.w, glyph.rect.h}, run->atlas, glyph.uv, look.paint, ui::SamplerKind::NearestClamp, ui::TexelEncoding::Coverage);
		if (cut)
			PopClip();
	}

	Vec2 Painter::Measure(std::string_view text, const TextLook& look) {
		const Vec2 extent = mTexts.Measure(text, look.size * mScale, look.weight);
		return Vec2(extent.x / mScale, extent.y / mScale);
	}

	void Painter::Icon(::daw::Icon icon, f32 x, f32 y, f32 size, Paint paint) {
		if (icon == ::daw::Icon::None || !IsVisible({x - size * 0.5f, y - size * 0.5f, size, size}))
			return;
		ui::RasterizedIcon image;
		if (!UISystem::GetVectorIconSystem()->GetIcon({mIcons.Get(icon), std::round(size * mScale), ui::IconPalette::Tint(Paint::White())}, image) || !image.atlas.IsValid())
			return;
		const Vec2 center = ToScreen(Vec2(x, y));
		EmitTexture({std::round(center.x - image.sizePx.x * 0.5f), std::round(center.y - image.sizePx.y * 0.5f), image.sizePx.x, image.sizePx.y}, image.atlas, image.uv, paint, ui::SamplerKind::NearestClamp, ui::TexelEncoding::Premultiplied);
	}
}
