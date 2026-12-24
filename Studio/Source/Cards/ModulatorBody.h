#pragma once

#include "Cards/CardBody.h"
#include "Cards/LinkList.h"
#include "Devices/DeviceParams.h"

#include <array>
#include <optional>

namespace daw {
	class ModulatorBody final : public CardBody {
	public:
		ModulatorBody(Studio& studio, ElementHandle parent, DeviceID device);

		f32 GetWidth() const override { return 500.0f; }
		void Update(const Device& device) override;
	private:
		class Lane final : public Canvas {
		public:
			Lane(ModulatorBody& body, ElementHandle parent, u32 index) : Canvas(body.mKit, parent, "graph modulator-lane"), mBody(body), mIndex(index) {}
			void Update();
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
			void OnDrag(Vec2 at) override { Paint(at); }
			void OnRelease() override { End(); }
		private:
			void Begin(Vec2 at, bool heightsOnly);
			void Paint(Vec2 at);
			void End();
			void DrawSteps(Painter& painter, u32 steps);

			ModulatorBody& mBody;
			u32 mIndex;
			std::optional<Vec2> mLast;
			bool mHeightsOnly = false;
			bool mRight = false;
			ModulatorLane mPainted;
		};
		class Palette final : public Canvas {
		public:
			Palette(ModulatorBody& body, ElementHandle parent) : Canvas(body.mKit, parent, "graph"), mBody(body) {}
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
		private:
			static constexpr u32 kColumns = 3;
			static constexpr u32 kRows = (modulator::StepCurveCount + kColumns - 1) / kColumns;
			ModulatorBody& mBody;
		};
		u32 GetMode() const { return (u32)std::lround(mValues[modulator::Mode]); }
		u32 GetSteps() const { return (u32)std::lround(mValues[modulator::Steps]); }
		u32 GetBrush() const { return std::min((u32)GetSetting("brush", modulator::RampDown), (u32)modulator::StepCurveCount - 1); }
		void Roll();

		std::vector<f64> mValues;
		Modulator mPattern;

		std::unique_ptr<ValueBox> mRate;
		std::unique_ptr<ChoiceBox> mDivision;
		ElementHandle mMap;
		ElementHandle mTargets;
		LinkList mLinks{mStudio};
		std::array<std::unique_ptr<ChoiceBox>, 2> mShapes;
		std::unique_ptr<Palette> mPalette;
		std::unique_ptr<ValueBox> mSteps;
		ElementHandle mSnap;
		std::array<std::unique_ptr<Lane>, 2> mLanes;
	};
}
