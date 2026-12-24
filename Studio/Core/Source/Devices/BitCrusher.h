#pragma once

#include "Devices/Processor.h"

namespace daw {
	class BitCrusherProcessor : public BuiltInProcessor {
	public:
		BitCrusherProcessor() : BuiltInProcessor("BitCrusher") {}
	protected:
		void ResetState() override;
		void Render(ProcessContext& context, u32 begin, u32 end) override;
	private:
		f32 mPhase = 0.0f;
		f32 mHeld[2] = {};
	};
}
