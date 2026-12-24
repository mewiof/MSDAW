#pragma once

#include "App/SystemLoad.h"
#include "App/View.h"
#include "Kit/Canvas.h"

#include <memory>

namespace daw {
	class MenuBar : View {
	public:
		MenuBar(Studio& studio, ElementHandle parent);

		void Update();
	private:
		using Items = Vector<ui::Widgets::MenuItem>;
		void FillFile(Items& items);
		void FillEdit(Items& items);
		void FillSong(Items& items);
		void FillTransport(Items& items);
		void FillView(Items& items);

		class LoadCell : public Canvas {
		public:
			LoadCell(Kit& kit, ElementHandle parent, std::string_view name);
			void Show(f32 level, f32 warm, f32 hot, std::string text);
		protected:
			void Draw(Painter& painter) override;
		private:
			std::string mName;
			std::string mText;
			f32 mLevel = 0.0f;
			f32 mHeat = 0.0f;
		};

		SystemLoad mLoad;
		ElementHandle mNotice;
		std::unique_ptr<LoadCell> mProcessor;
		std::unique_ptr<LoadCell> mMemory;
		std::string mProcessorTip;
		std::string mMemoryTip;
	};
}
