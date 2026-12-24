#pragma once

#include "Cards/CardBody.h"
#include "Cards/ChainList.h"
#include "Cards/LinkList.h"

#include <array>

namespace daw {
	class CardRow;

	class RackBody final : public CardBody {
	public:
		RackBody(Studio& studio, ElementHandle parent, const Device& device, u32 depth);
		~RackBody() override;

		f32 GetWidth() const override { return 0.0f; }
		void Update(const Device& device) override;
		Card* Find(DeviceID device) override;
	private:
		struct Cell {
			ElementHandle box;
			std::unique_ptr<Knob> knob;
			ElementHandle map;
		};
		void MakeMacros(ElementHandle parent);
		void MakeCells(u32 count);
		void UpdateMacros(const Device& device);
		void FillMacroMenu(u32 macro, std::vector<ui::Widgets::MenuItem>& items);
		void RenameMacro(u32 macro);
		void SetMacroCount(i32 change);
		void OpenChain(ChainID chain);

		u32 mDepth;
		IconButton mShowMacros;
		IconButton mShowChains;
		IconButton mShowDevices;

		ElementHandle mMacros;
		ElementHandle mMap;
		ElementHandle mCount;
		ElementHandle mOffered;
		IconButton mList;
		std::array<ElementHandle, 2> mRows;
		std::vector<Cell> mCells;
		LinkList mLinks{mStudio};
		ColorPalette mPalette{mStudio};

		ElementHandle mChainsPart;
		std::unique_ptr<ChainList> mChains;

		ElementHandle mDevicesPart;
		std::unique_ptr<CardRow> mDevices;
	};
}
