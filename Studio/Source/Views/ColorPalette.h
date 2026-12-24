#pragma once

#include "App/View.h"
#include "Kit/Canvas.h"

#include <functional>
#include <memory>

namespace daw {
	class ColorPalette : View {
	public:
		using Setter = std::function<void(Color color, const void* owner)>;

		explicit ColorPalette(Studio& studio) : View(studio) {}
		~ColorPalette() { Close(); }

		void Open(Vec2 anchor, Color current, bool optional, Setter onPick);
		void Close();
	private:
		class Swatches final : public Canvas {
		public:
			Swatches(ColorPalette& palette, ElementHandle parent) : Canvas(palette.mKit, parent, "swatches"), mPalette(palette) {}
		protected:
			void Draw(Painter& painter) override;
			void OnRelease() override;
		private:
			ColorPalette& mPalette;
		};
		void Mix();

		ElementHandle mRoot;
		std::unique_ptr<Swatches> mSwatches;
		ElementHandle mMix;
		Color mCurrent;
		Setter mOnPick;
	};
}
