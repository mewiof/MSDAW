#include "Engine/Playhead.h"

#include <algorithm>
#include <cmath>

namespace daw {
	namespace {
		constexpr f64 kFollow = 5.0;
		constexpr f64 kLostSeconds = 0.08;
		constexpr f64 kMemorySeconds = 1.0;
	}

	void Playhead::Update(u64 rendered, f64 late, f64 seconds, f64 sampleRate) {
		const f64 passed = std::max(seconds - mSeconds, 0.0);
		mIdle = rendered == mRendered ? mIdle + passed : 0.0;
		mRendered = rendered;
		mSeconds = seconds;
		mLate = late;
		mRate = sampleRate;
		const f64 guess = mGuess + passed * sampleRate;
		const f64 error = (f64)rendered - guess;
		if (std::abs(error) > kLostSeconds * sampleRate || mIdle > kLostSeconds)
			mGuess = (f64)rendered;
		else
			mGuess = std::max(guess + error * -std::expm1(-passed * kFollow), mGuess);
		while (mTurns.size() > 1 && (f64)mTurns[1].jump.clock <= mGuess - late - kMemorySeconds * sampleRate)
			mTurns.pop_front();
	}

	void Playhead::Add(const Jump& jump, std::shared_ptr<const TempoMap> tempo) {
		if (!mTurns.empty() && mTurns.back().jump.clock == jump.clock)
			mTurns.pop_back();
		mTurns.push_back({jump, std::move(tempo)});
	}

	Playhead::Place Playhead::Get(f64 seconds) const {
		if (mTurns.empty())
			return {};
		const f64 heard = mGuess - mLate + (seconds - mSeconds) * mRate;
		const Turn* turn = &mTurns.front();
		for (const Turn& next : mTurns) {
			if ((f64)next.jump.clock <= heard)
				turn = &next;
		}
		Place place = {turn->jump.beat, turn->jump.playing, turn->jump.generation};
		if (place.playing)
			place.beat = turn->tempo->GetBeat(turn->tempo->GetSeconds(place.beat) + std::max(heard - (f64)turn->jump.clock, 0.0) / mRate);
		return place;
	}
}
