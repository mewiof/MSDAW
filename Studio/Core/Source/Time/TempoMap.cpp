#include "Time/TempoMap.h"

#include <algorithm>
#include <cmath>

namespace daw {
	static constexpr f64 kSlowest = 1.0;

	static f64 SegmentSeconds(f64 bpm, f64 slope, f64 beats) {
		if (std::abs(slope * beats) < bpm * 1e-9)
			return beats * 60.0 / bpm;
		return 60.0 / slope * std::log1p(slope * beats / bpm);
	}

	void TempoMap::Append(f64 beat, f64 bpm, f64 slope) {
		const Segment& last = mSegments.back();
		const f64 seconds = last.seconds + SegmentSeconds(last.bpm, last.slope, beat - last.beat);
		if (beat > last.beat)
			mSegments.push_back({beat, seconds, bpm, slope});
		else
			mSegments.back() = {beat, seconds, bpm, slope};
	}

	TempoMap::TempoMap(f64 bpm, const std::vector<CurvePoint>& automation) {
		const auto tempo = [](f64 value) { return std::max(value, kSlowest); };
		mSegments.push_back({0.0, 0.0, tempo(automation.empty() ? bpm : curves::Evaluate(automation, 0.0)), 0.0});
		for (usize i = 0; i + 1 < automation.size(); ++i) {
			const CurvePoint& from = automation[i];
			const CurvePoint& to = automation[i + 1];
			if (to.beat <= from.beat || to.beat <= 0.0)
				continue;
			const u32 parts = std::abs(from.tension) > 0.001f && from.value != to.value ? 64 : 1;
			const f64 length = (to.beat - from.beat) / parts;
			for (u32 part = 0; part < parts; ++part) {
				const f64 begin = from.beat + part * length;
				const f64 end = part + 1 == parts ? to.beat : from.beat + (part + 1) * length;
				if (end <= 0.0)
					continue;
				const f64 beat = std::max(begin, 0.0);
				const f64 first = tempo(from.value + curves::Shape((beat - from.beat) / (to.beat - from.beat), from.tension) * (to.value - from.value));
				const f64 last = tempo(from.value + curves::Shape(((end - from.beat) / (to.beat - from.beat)), from.tension) * (to.value - from.value));
				Append(beat, first, (last - first) / (end - beat));
			}
		}
		if (!automation.empty() && automation.back().beat > 0.0)
			Append(automation.back().beat, tempo(automation.back().value), 0.0);
	}

	f64 TempoMap::GetSeconds(f64 beat) const {
		const auto next = std::upper_bound(mSegments.begin(), mSegments.end(), beat, [](f64 at, const Segment& segment) { return at < segment.beat; });
		if (next == mSegments.begin())
			return beat * 60.0 / mSegments.front().bpm;
		const Segment& segment = *(next - 1);
		return segment.seconds + SegmentSeconds(segment.bpm, segment.slope, beat - segment.beat);
	}

	f64 TempoMap::GetBeat(f64 seconds) const {
		const auto next = std::upper_bound(mSegments.begin(), mSegments.end(), seconds, [](f64 at, const Segment& segment) { return at < segment.seconds; });
		if (next == mSegments.begin())
			return seconds * mSegments.front().bpm / 60.0;
		const Segment& segment = *(next - 1);
		const f64 minutes = (seconds - segment.seconds) / 60.0;
		if (std::abs(segment.slope * minutes) < 1e-9)
			return segment.beat + minutes * segment.bpm;
		return segment.beat + segment.bpm / segment.slope * std::expm1(segment.slope * minutes);
	}

	f64 TempoMap::GetBPM(f64 beat) const {
		const auto next = std::upper_bound(mSegments.begin(), mSegments.end(), beat, [](f64 at, const Segment& segment) { return at < segment.beat; });
		const Segment& segment = next == mSegments.begin() ? *next : *(next - 1);
		return segment.bpm + segment.slope * std::max(beat - segment.beat, 0.0);
	}

	i64 TempoMap::GetFrame(f64 beat, f64 sampleRate) const {
		return (i64)std::llround(GetSeconds(beat) * sampleRate);
	}
}
