#pragma once

#include "Base/Types.h"
#include "Engine/Renderer.h"
#include "Time/TempoMap.h"

#include <deque>
#include <memory>

namespace daw {
	class Playhead {
	public:
		void Update(u64 rendered, f64 late, f64 seconds, f64 sampleRate);
		void Add(const Jump& jump, std::shared_ptr<const TempoMap> tempo);

		struct Place {
			f64 beat = 0.0;
			bool playing = false;
			u32 generation = 0;
		};
		Place Get(f64 seconds) const;
	private:
		struct Turn {
			Jump jump;
			std::shared_ptr<const TempoMap> tempo;
		};

		f64 mGuess = 0.0;
		f64 mSeconds = 0.0;
		f64 mLate = 0.0;
		f64 mRate = 48000.0;
		u64 mRendered = 0;
		f64 mIdle = 0.0;
		std::deque<Turn> mTurns;
	};
}
