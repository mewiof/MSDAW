#include "Views/GridControl.h"

namespace daw {
	GridControl::GridControl(Studio& studio, ElementHandle parent, Settings settings) : View(studio), mSettings(std::move(settings)) {
		mNumerator = AddNumber(parent, false);
		mKit.Label(parent, "/", mSettings.slash);
		mDenominator = AddNumber(parent, true);
		mAutomatic = mKit.Button(parent, "Auto", [this] {
			GridSetting setting = mSettings.get();
			setting.automatic = !setting.automatic;
			mSettings.set(setting);
		}, mSettings.button);
		GetContext().SetTooltip(mAutomatic, "Grid follows the zoom");
	}

	std::unique_ptr<ValueBox> GridControl::AddNumber(ElementHandle parent, bool below) {
		const auto get = [this, below] {
			const auto [numerator, denominator] = grid::GetFraction(mSettings.get(), mSettings.getScale(), mDocument.Get().signature);
			return (f64)(below ? denominator : numerator);
		};
		const auto set = [this, below](f64 value, const Gesture&) {
			GridSetting setting = mSettings.get();
			(below ? setting.denominator : setting.numerator) = (u32)value;
			mSettings.set(setting);
		};
		const ParamSpec spec = below ? MakeCount("Grid", 1, 128, 4) : MakeCount("Grid", 1, 32, 1);
		std::unique_ptr<ValueBox> box = std::make_unique<ValueBox>(mStudio, parent, std::make_unique<NumberSource>(spec, get, set), mSettings.number);
		box->SetFilled(false);
		box->wheels = true;
		GetContext().SetTooltip(box->GetElement(), "Length of a grid cell (fraction of a whole note)");
		return box;
	}

	void GridControl::Update() {
		const bool automatic = mSettings.get().automatic;
		mNumerator->SetEnabled(!automatic);
		mDenominator->SetEnabled(!automatic);
		mKit.SetClass(mAutomatic, "button-on", automatic);
	}
}
