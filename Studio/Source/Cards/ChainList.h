#pragma once

#include "App/View.h"
#include "Views/ColorPalette.h"
#include "Views/LevelMeter.h"
#include "Views/TrackDrop.h"
#include "Views/ValueControl.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace daw {
	class ChainList final : View {
	public:
		ChainList(Studio& studio, ElementHandle parent, DeviceID rack, std::function<void(ChainID)> onOpen);

		void Update(const Rack& rack, ChainID open);
	private:
		class Row final : public Canvas, View {
		public:
			Row(ChainList& list, ElementHandle parent, ChainID chain);

			ChainID GetChain() const { return mChain; }
			void Update(const Chain& chain, Color color, bool open);
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
			void OnDrag(Vec2 at) override;
			void OnRelease() override;
			void OnDoubleClick(Vec2) override { Rename(); }
			void OnRightClick(Vec2 at) override;
			bool OnDragOver(Vec2 at) override;
			void OnDrop(Vec2 at) override;
		private:
			void Rename();

			ChainList& mList;
			ChainID mChain;
			std::string mName;
			Paint mPaint;
			bool mOpen = false;
			IconButton mMute;
			IconButton mSolo;
			std::unique_ptr<ValueBox> mVolume;
			std::unique_ptr<ValueBox> mPan;
			LevelMeter mMeter;
			bool mMoving = false;
		};
		usize FindGap(f32 y) const;
		void Toggle(ChainID chain, bool Mixer::* flag, std::string_view label);

		DeviceID mRack;
		std::function<void(ChainID)> mOnOpen;
		ElementHandle mRows;
		std::vector<std::unique_ptr<Row>> mList;
		TrackDrop mDrops{mStudio};
		ColorPalette mPalette{mStudio};
		std::optional<usize> mGap;
	};
}
