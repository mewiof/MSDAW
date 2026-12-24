#pragma once

#include "App/View.h"
#include "Views/ValueControl.h"

#include <memory>
#include <vector>

namespace daw {
	class Card;

	class CardBody : protected View {
	public:
		CardBody(Studio& studio, DeviceID device) : View(studio), mDevice(device) {}
		virtual ~CardBody() = default;

		virtual f32 GetWidth() const { return 280.0f; }
		virtual void Update(const Device& device) = 0;
		virtual Card* Find(DeviceID) { return nullptr; }
	protected:
		DeviceID GetDevice() const { return mDevice; }
		ParamRef GetParam(ParamKey key) const { return {mDevice, key, {}}; }
		template <typename Monitor>
		std::shared_ptr<Monitor> Watch() {
			const DeviceRuntime* runtime = mEngine.GetRuntime().FindDevice(mDevice);
			std::shared_ptr<Monitor> monitor = runtime && runtime->processor ? std::dynamic_pointer_cast<Monitor>(runtime->processor->GetMonitor()) : nullptr;
			if (monitor)
				monitor->Watch();
			return monitor;
		}
		f64 GetSetting(std::string_view name, f64 fallback) const;
		void SetSetting(std::string_view name, f64 value) { mDocument.view.devices[mDevice].Set(name, value); }
		std::vector<f64> GetLiveValues(const Device& device) const;
		ValueControl& AddControl(ElementHandle parent, ParamKey key);
		void Keep(std::unique_ptr<ValueControl> control) { mControls.push_back(std::move(control)); }
	private:
		DeviceID mDevice;
		std::vector<std::unique_ptr<ValueControl>> mControls;
	};

	std::unique_ptr<CardBody> MakeCardBody(Studio& studio, ElementHandle parent, const Device& device, u32 depth);
}
