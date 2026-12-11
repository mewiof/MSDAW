#pragma once

// ================================================================
// BOTTOM PANEL
// ================================================================

// the panel under the arrangement shows one view at a time, picked from the strip of
// tabs along its top, and folding it away leaves only that strip. the view it shows is
// editor state and the fold is an app setting that outlives the session, but a single
// click on a tab can change both - so the click is decided here, where a test can drive
// it without a window, and the strip only draws what comes back
namespace BottomPanel {

	struct State {
		// the view the panel shows. a fold keeps it, so the panel opens back onto it
		int activeTab = 0;
		bool collapsed = false; // folded down to the tab strip
	};

	// the lit tab stands for the view on screen. a folded panel has nothing on screen,
	// so it lights no tab - and a strip with nothing lit is what says any tab opens it
	inline bool IsTabLit(const State& state, int tab) {
		return !state.collapsed && state.activeTab == tab;
	}

	// a tab toggles the panel as well as switching its view. the lit tab's view is
	// already showing, so clicking it again can only mean putting the panel away; any
	// other tab - which on a folded panel is every tab - asks to see its view
	inline State ClickTab(const State& state, int tab) {
		return {tab, IsTabLit(state, tab)};
	}

} // namespace BottomPanel
