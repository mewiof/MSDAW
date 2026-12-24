#pragma once

#include "Base/Types.h"

namespace daw {
	struct RenderPlan;
	class Timeline;

	class Metronome {
	public:
		void Render(const RenderPlan& plan, const Timeline& timeline, u64 clock, f32* left, f32* right);
	private:
		void Play(f64 sampleRate, u32 from, u32 to, f32* left, f32* right);

		f64 mPitch = 0.0;
		f64 mPhase = 0.0;
		f32 mLevel = 0.0f;
	};
}
