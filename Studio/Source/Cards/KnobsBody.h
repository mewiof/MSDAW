#pragma once

#include "Cards/CardBody.h"

namespace daw {
	class KnobsBody final : public CardBody {
	public:
		KnobsBody(Studio& studio, ElementHandle parent, const Device& device);

		f32 GetWidth() const override { return Knob::kWidth * 2.0f + (mMeter ? 60.0f : 24.0f); }
		void Update(const Device& device) override;
	private:
		class Meter final : public Canvas {
		public:
			Meter(Kit& kit, ElementHandle parent) : Canvas(kit, parent, "reduction") {}
			void Show(f32 gain, f64 seconds);
		protected:
			void Draw(Painter& painter) override;
		private:
			f32 mDb = 0.0f;
			f32 mHeldDb = 0.0f;
			f64 mHeldUntil = 0.0;
			f64 mSeconds = 0.0;
		};
		std::unique_ptr<Meter> mMeter;
	};
}
