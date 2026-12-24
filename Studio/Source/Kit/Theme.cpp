#include "Kit/Theme.h"

#include <cmath>
#include <format>
#include <string>

namespace daw {
	namespace {
		f32 GetLuminance(Paint paint) {
			const auto linear = [](f32 channel) { return channel <= 0.04045f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f); };
			return 0.2126f * linear(paint.r) + 0.7152f * linear(paint.g) + 0.0722f * linear(paint.b);
		}

		f32 GetContrast(Paint a, Paint b) {
			const f32 first = GetLuminance(a);
			const f32 second = GetLuminance(b);
			return (Math::Max(first, second) + 0.05f) / (Math::Min(first, second) + 0.05f);
		}
	}

	void theme::Install(ui::Context& context) {
		ui::Widgets::EnsureSkin(context);
#define DAW_COLOR(name, css, value) {"--daw-" css, value},
		static constexpr ui::StyleVarDesc kColors[] = {DAW_THEME_COLORS(DAW_COLOR)};
#undef DAW_COLOR
		context.SetStyleVars(kColors);
#define DAW_SIZE(name, css, value) context.SetStyleVar(StringHash("--daw-" css), std::format("{}", value));
		DAW_THEME_SIZES(DAW_SIZE)
#undef DAW_SIZE

		struct Dress {
			const char* widget;
			const char* token;
		};
		static constexpr Dress kDress[] = {
			{"--slt-surface", "--daw-panel"},
			{"--slt-well-hover", "--daw-raised"},
			{"--slt-well-active", "--daw-hover"},
			{"--slt-field", "--daw-well"},
			{"--slt-field-top", "--daw-border"},
			{"--slt-control", "--daw-button"},
			{"--slt-control-hover", "--daw-button-hover"},
			{"--slt-control-active", "--daw-button-pressed"},
			{"--slt-button-default", "--daw-accent"},
			{"--slt-button-default-hover", "--daw-accent-hover"},
			{"--slt-button-default-active", "--daw-accent-pressed"},
			{"--slt-button-default-text", "--daw-text-dark"},
			{"--slt-row-hover", "--daw-ghost-hover"},
			{"--slt-row-active", "--daw-ghost-pressed"},
			{"--slt-slider-knob", "--daw-knob-value"},
			{"--slt-slider-knob-hover", "--daw-text"},
			{"--slt-slider-knob-active", "--daw-text-muted"},
			{"--slt-scroll-thumb", "--daw-pressed"},
			{"--slt-scroll-thumb-hover", "--daw-button-pressed"},
			{"--slt-scroll-thumb-active", "--daw-text-muted"},
			{"--slt-menu-bar-hover", "--daw-ghost-hover"},
			{"--slt-menu-bar-active", "--daw-ghost-pressed"},
			{"--slt-splitter", "--daw-divider"},
			{"--slt-accent", "--daw-accent"},
			{"--slt-accent-hover", "--daw-hover"},
			{"--slt-accent-active", "--daw-pressed"},
			{"--slt-accent-focus", "--daw-accent"},
			{"--slt-selected", "--daw-hover"},
			{"--slt-selected-active", "--daw-pressed"},
			{"--slt-drop", "--daw-accent-muted"},
			{"--slt-popup-scrim", "--daw-scrim"},
			{"--slt-tooltip", "--daw-overlay"},
			{"--slt-text", "--daw-text"},
			{"--slt-text-dim", "--daw-text-muted"},
			{"--slt-tab-text", "--daw-text"},
			{"--slt-menu-text", "--daw-text-muted"},
			{"--slt-payload-ghost", "--daw-overlay"},
			{"--slt-payload-ghost-text", "--daw-text"},
			{"--slt-ghost-border", "--daw-border-strong"},
		};
		for (const Dress& dress : kDress)
			context.SetStyleVar(StringHash(dress.widget), std::format("var({})", dress.token));
		context.SetStyleVar(StringHash("--slt-well"), "transparent");
		context.SetStyleVar(StringHash("--slt-radius"), "var(--daw-radius)");
		context.SetStyleVar(StringHash("--slt-radius-sm"), "var(--daw-radius)");
		context.SetStyleVar(StringHash("--slt-radius-lg"), "var(--daw-radius-popup)");
	}

	Paint ToPaint(Color color) {
		constexpr f32 kStep = 1.0f / 255.0f;
		return Paint((f32)color.red * kStep, (f32)color.green * kStep, (f32)color.blue * kStep, (f32)color.alpha * kStep);
	}

	Paint WithAlpha(Paint paint, f32 alpha) {
		paint.a = alpha;
		return paint;
	}

	Paint Mix(Paint from, Paint to, f32 amount) {
		return Paint::Lerp(from, to, amount);
	}

	Paint ReadableOn(Paint ground) {
		return GetContrast(ground, theme::kText) >= GetContrast(ground, theme::kTextDark) ? theme::kText : theme::kTextDark;
	}
}
