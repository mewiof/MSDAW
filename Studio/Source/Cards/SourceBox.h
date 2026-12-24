#pragma once

#include "App/View.h"
#include "Kit/Canvas.h"

namespace daw {
	class SourceBox final : public Canvas, View {
	public:
		SourceBox(Studio& studio, ElementHandle parent, DeviceID device, std::string_view classes = "value-box") : Canvas(studio.GetKit(), parent, classes), View(studio), mDevice(device) {}
	protected:
		void Draw(Painter& painter) override;
		void OnRelease() override;
	private:
		DeviceID mDevice;
	};
}
