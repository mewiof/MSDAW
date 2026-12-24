#pragma once

#include "Cards/CardBody.h"
#include "Devices/Phaser.h"
#include "Screen/LogAxis.h"

#include <optional>

namespace daw {
	class PhaserBody final : public CardBody {
	public:
		PhaserBody(Studio& studio, ElementHandle parent, DeviceID device);

		f32 GetWidth() const override { return 480.0f; }
		void Update(const Device& device) override;
	private:
		class Field final : public Canvas {
		public:
			Field(PhaserBody& body, ElementHandle parent) : Canvas(body.mKit, parent, "graph"), mBody(body) {}
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
			void OnDrag(Vec2 at) override;
			void OnRelease() override;
			void OnDoubleClick(Vec2 at) override;
		private:
			LogAxis GetAxis() const { return {phaser::kMinFrequency, phaser::kMaxFrequency, 0.0, std::max(GetWidth(), 1.0f)}; }
			f32 ToY(f64 feedback) const { return (1.0f - (f32)(feedback / kMost)) * GetHeight(); }

			static constexpr f64 kMost = 0.99;
			PhaserBody& mBody;
			Vec2 mHand;
			Vec2 mLast;
		};
		std::unique_ptr<Knob> MakeKnob(ElementHandle parent, ParamKey key, const char* label, const char* tooltip, std::string_view classes = "knob");
		std::unique_ptr<ChoiceBox> MakeChoice(ElementHandle parent, ParamKey key, const char* tooltip);

		std::vector<f64> mValues;
		std::shared_ptr<PhaserMonitor> mMonitor;

		std::unique_ptr<ValueBox> mColor;
		std::unique_ptr<Field> mField;
		std::unique_ptr<Knob> mRate;
		std::unique_ptr<ChoiceBox> mDivision;
		std::unique_ptr<Knob> mPhase;
		std::unique_ptr<Knob> mSpin;
		std::unique_ptr<ChoiceBox> mStereo;
	};
}
