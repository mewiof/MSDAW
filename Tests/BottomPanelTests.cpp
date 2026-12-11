#include "PrecompHeader.h"
#include <gtest/gtest.h>

#include "Views/BottomPanel.h"

// ================================================================
// BOTTOM PANEL
// ================================================================

// the tabs under the arrangement switch the panel's view and fold it away. the strip
// only draws what a click decided, so these pin down what one click does from each
// state the strip can be in, and which tab it lights there

TEST(BottomPanel, ClickingTheLitTabFoldsThePanel) {
	const BottomPanel::State open{1, false};
	const BottomPanel::State next = BottomPanel::ClickTab(open, 1);

	EXPECT_TRUE(next.collapsed);
	// the fold keeps the view, so the panel opens back onto what it was showing
	EXPECT_EQ(next.activeTab, 1);
}

TEST(BottomPanel, ClickingAnotherTabSwitchesWithoutFolding) {
	const BottomPanel::State open{0, false};
	const BottomPanel::State next = BottomPanel::ClickTab(open, 1);

	EXPECT_FALSE(next.collapsed);
	EXPECT_EQ(next.activeTab, 1);
}

TEST(BottomPanel, AnyTabOpensAFoldedPanel) {
	// the tab the panel was showing before it folded included: a folded strip lights
	// nothing, so that tab looks like every other one and has to open the panel the same
	for (int tab = 0; tab < 2; ++tab) {
		const BottomPanel::State folded{0, true};
		const BottomPanel::State next = BottomPanel::ClickTab(folded, tab);

		EXPECT_FALSE(next.collapsed) << "tab " << tab;
		EXPECT_EQ(next.activeTab, tab) << "tab " << tab;
	}
}

TEST(BottomPanel, AFoldedPanelLightsNoTab) {
	const BottomPanel::State folded{1, true};
	EXPECT_FALSE(BottomPanel::IsTabLit(folded, 0));
	EXPECT_FALSE(BottomPanel::IsTabLit(folded, 1));

	// open, the view on screen is the one lit
	const BottomPanel::State open{1, false};
	EXPECT_FALSE(BottomPanel::IsTabLit(open, 0));
	EXPECT_TRUE(BottomPanel::IsTabLit(open, 1));
}
