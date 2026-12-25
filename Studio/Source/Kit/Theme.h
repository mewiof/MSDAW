#pragma once

#include "Shalltear.h"

#include "Model/Color.h"

namespace daw {
	namespace ui = ::Shalltear::UI;
	using Paint = ::Shalltear::Color;

#define DAW_THEME_COLORS(X)                                                                                                    \
	X(Divider, "divider", "#161616")                                                                                           \
	X(Deep, "deep", "#181818")                                                                                                 \
	X(Border, "border", "#1c1c1c")                                                                                             \
	X(Chrome, "chrome", "#1e1e1e")                                                                                             \
	X(Well, "well", "#242424")                                                                                                 \
	X(Ground, "ground", "#2a2a2a")                                                                                             \
	X(LaneGroup, "lane-group", "#2f2f2f")                                                                                      \
	X(RackInner, "rack-inner", "#303030")                                                                                      \
	X(Header, "header", "#323232")                                                                                             \
	X(Lane, "lane", "#373737")                                                                                                 \
	X(Panel, "panel", "#3a3a3a")                                                                                               \
	X(Device, "device", "#3c3c3c")                                                                                             \
	X(LaneSelected, "lane-selected", "#404040")                                                                                \
	X(Raised, "raised", "#424242")                                                                                             \
	X(DeviceTitle, "device-title", "#4a4a4a")                                                                                  \
	X(DeviceTitleSelected, "device-title-selected", "#626262")                                                                 \
	X(Hover, "hover", "#4e4e4e")                                                                                               \
	X(Pressed, "pressed", "#606060")                                                                                           \
	X(BorderStrong, "border-strong", "#686868")                                                                                \
	X(Overlay, "overlay", "#141414f2")                                                                                         \
	X(Scrim, "scrim", "#00000073")                                                                                             \
	X(Shadow, "shadow", "#00000080")                                                                                           \
	X(Button, "button", "#545454")                                                                                             \
	X(ButtonHover, "button-hover", "#626262")                                                                                  \
	X(ButtonPressed, "button-pressed", "#707070")                                                                              \
	X(GhostHover, "ghost-hover", "#ffffff16")                                                                                  \
	X(GhostPressed, "ghost-pressed", "#ffffff28")                                                                              \
	X(ValueFill, "value-fill", "#585858")                                                                                      \
	X(ValueFillActive, "value-fill-active", "#80541c")                                                                         \
	X(KnobTrack, "knob-track", "#202020")                                                                                      \
	X(KnobValue, "knob-value", "#c4c4c4")                                                                                      \
	X(Text, "text", "#e0e0e0")                                                                                                 \
	X(TextMuted, "text-muted", "#9c9c9c")                                                                                      \
	X(TextDim, "text-dim", "#6e6e6e")                                                                                          \
	X(TextDark, "text-dark", "#141414")                                                                                        \
	X(Accent, "accent", "#e89834")                                                                                             \
	X(AccentHover, "accent-hover", "#f6ac50")                                                                                  \
	X(AccentPressed, "accent-pressed", "#cc7e24")                                                                              \
	X(AccentMuted, "accent-muted", "#8a5e2a")                                                                                  \
	X(AccentWash, "accent-wash", "#e898342c")                                                                                  \
	X(Solo, "solo", "#5e94d4")                                                                                                 \
	X(Automation, "automation", "#dc5c4e")                                                                                     \
	X(Recording, "recording", "#e2463c")                                                                                       \
	X(Success, "success", "#68be70")                                                                                           \
	X(Danger, "danger", "#de584c")                                                                                             \
	X(GridSub, "grid-sub", "#ffffff09")                                                                                        \
	X(GridBeat, "grid-beat", "#ffffff12")                                                                                      \
	X(GridBar, "grid-bar", "#ffffff22")                                                                                        \
	X(Playhead, "playhead", "#ececec")                                                                                         \
	X(SelectionFill, "selection-fill", "#ffffff14")                                                                            \
	X(SelectionStroke, "selection-stroke", "#dcdcdcd2")                                                                        \
	X(Ghost, "ghost", "#bebebe80")                                                                                             \
	X(ClipText, "clip-text", "#ececec")                                                                                        \
	X(ClipTextDim, "clip-text-dim", "#969696")                                                                                 \
	X(ClipBorder, "clip-border", "#00000078")                                                                                  \
	X(ClipDisabled, "clip-disabled", "#565656")                                                                                \
	X(ClipLinked, "clip-linked", "#78c8e6eb")                                                                                  \
	X(CurveLine, "curve-line", "#c85f4d")                                                                                      \
	X(CurvePoint, "curve-point", "#ecbe60")                                                                                    \
	X(CurveHandle, "curve-handle", "#bebebebe")                                                                                \
	X(KeyWhite, "key-white", "#d4d4d4")                                                                                        \
	X(KeyBlack, "key-black", "#262626")                                                                                        \
	X(KeyText, "key-text", "#282828")                                                                                          \
	X(RowWhite, "row-white", "#3a3a3a")                                                                                        \
	X(RowBlack, "row-black", "#303030")                                                                                        \
	X(Note, "note", "#e29c48")                                                                                                 \
	X(NoteSelected, "note-selected", "#f6ce8c")                                                                                \
	X(GraphGround, "graph-ground", "#1a1a1a")                                                                                  \
	X(GraphCurve, "graph-curve", "#eca648")                                                                                    \
	X(GraphCool, "graph-cool", "#7caad2")                                                                                      \
	X(SpectrumFill, "spectrum-fill", "#a0a0a02c")                                                                              \
	X(SpectrumEdge, "spectrum-edge", "#6a6a6a")                                                                                \
	X(SpectrumFillCool, "spectrum-fill-cool", "#7caad228")                                                                     \
	X(SpectrumEdgeCool, "spectrum-edge-cool", "#5a7288")                                                                       \
	X(SonogramLow, "sonogram-low", "#141414")                                                                                  \
	X(SonogramMiddle, "sonogram-middle", "#405678")                                                                            \
	X(SonogramHigh, "sonogram-high", "#f0c478")                                                                                \
	X(MeterGround, "meter-ground", "#141414")                                                                                  \
	X(MeterLow, "meter-low", "#5cba68")                                                                                        \
	X(MeterMiddle, "meter-middle", "#d6c048")                                                                                  \
	X(MeterHigh, "meter-high", "#de5446")

#define DAW_THEME_SIZES(X)                                                                                                     \
	X(FontBody, "font-body", 13)                                                                                               \
	X(FontCaption, "font-caption", 11)                                                                                         \
	X(FontTime, "font-time", 15)                                                                                               \
	X(MenuHeight, "menu-height", 24)                                                                                           \
	X(TransportHeight, "transport-height", 40)                                                                                 \
	X(RulerHeight, "ruler-height", 34)                                                                                         \
	X(TabHeight, "tab-height", 24)                                                                                             \
	X(CardTitleHeight, "card-title-height", 22)                                                                                \
	X(ControlHeight, "control-height", 20)                                                                                     \
	X(RowHeight, "row-height", 20)                                                                                             \
	X(ScrollBar, "scroll-bar", 10)                                                                                             \
	X(LibraryRail, "library-rail", 26)                                                                                         \
	X(Radius, "radius", 2)                                                                                                     \
	X(RadiusPopup, "radius-popup", 4)

	namespace theme {
		inline constexpr Paint kNoPaint = Paint(0.0f, 0.0f, 0.0f, 0.0f);

#define DAW_COLOR(name, css, value) inline constexpr Paint k##name = Paint::FromHex(value);
#define DAW_SIZE(name, css, value) inline constexpr f32 k##name = value;
		DAW_THEME_COLORS(DAW_COLOR)
		DAW_THEME_SIZES(DAW_SIZE)
#undef DAW_COLOR
#undef DAW_SIZE

		inline constexpr f32 kClipTint = 0.36f;
		inline constexpr f32 kClipTintSelected = 0.56f;

		void Install(ui::Context& context);
	}

	Paint ToPaint(Color color);
	Paint WithAlpha(Paint paint, f32 alpha);
	Paint Mix(Paint from, Paint to, f32 amount);
	Paint ReadableOn(Paint ground);
}
