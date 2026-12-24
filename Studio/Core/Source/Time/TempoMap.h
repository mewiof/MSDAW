#pragma once

#include "Base/Types.h"
#include "Model/Curve.h"

#include <vector>

namespace daw {
	struct TimeSignature {
		u32 numerator = 4;
		u32 denominator = 4;

		f64 GetBeatsPerBar() const { return 4.0 * numerator / denominator; }
		bool operator==(const TimeSignature&) const = default;
	};

	class TempoMap {
	public:
		explicit TempoMap(f64 bpm = 120.0, const std::vector<CurvePoint>& automation = {});

		f64 GetSeconds(f64 beat) const;
		f64 GetBeat(f64 seconds) const;
		f64 GetBPM(f64 beat) const;

		i64 GetFrame(f64 beat, f64 sampleRate) const;
		f64 GetBeatAtFrame(i64 frame, f64 sampleRate) const { return GetBeat((f64)frame / sampleRate); }

		bool IsConstant() const { return mSegments.size() == 1; }
	private:
		struct Segment {
			f64 beat = 0.0;
			f64 seconds = 0.0;
			f64 bpm = 120.0;
			f64 slope = 0.0;
		};

		void Append(f64 beat, f64 bpm, f64 slope);

		std::vector<Segment> mSegments;
	};
}
