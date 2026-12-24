#pragma once

#include "Time/Grid.h"
#include "Views/ValueControl.h"

#include <functional>
#include <memory>

namespace daw {
	class GridControl final : View {
	public:
		struct Settings {
			std::function<GridSetting()> get;
			std::function<void(const GridSetting&)> set;
			std::function<f64()> getScale;
			std::string_view number;
			std::string_view slash;
			std::string_view button;
		};

		GridControl(Studio& studio, ElementHandle parent, Settings settings);

		void Update();
	private:
		std::unique_ptr<ValueBox> AddNumber(ElementHandle parent, bool below);

		Settings mSettings;
		std::unique_ptr<ValueBox> mNumerator;
		std::unique_ptr<ValueBox> mDenominator;
		ElementHandle mAutomatic;
	};
}
