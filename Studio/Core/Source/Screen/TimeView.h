#pragma once

#include "Base/Types.h"
#include "Time/Grid.h"

#include <string>
#include <vector>

namespace daw {
	struct TimeView {
		f64 beat = 0.0;
		f64 pixelsPerBeat = 60.0;

		f64 ToX(f64 at) const { return (at - beat) * pixelsPerBeat; }
		f64 ToBeat(f64 x) const { return beat + x / pixelsPerBeat; }

		void Zoom(f64 x, f64 factor, f64 minimum, f64 maximum);
		f64 Follow(f64 playhead, f64 width, bool continuous) const;
		f64 Reveal(f64 from, f64 to, f64 width) const;

		bool operator==(const TimeView&) const = default;
	};

	struct GridTick {
		f64 beat = 0.0;
		grid::Mark mark = grid::Mark::Part;
	};

	struct ScrollBar {
		static constexpr f64 kMinThumb = 24.0;

		f64 start = 0.0;
		f64 length = 0.0;
		f64 total = 0.0;
		f64 shown = 0.0;
		f64 position = 0.0;

		bool IsNeeded() const { return total > shown; }
		f64 GetThumbLength() const;
		f64 GetThumb() const;
		f64 ToPosition(f64 thumb) const;
	};

	namespace screen {
		f64 GetEdgeSpeed(f64 at, f64 size);

		std::vector<GridTick> GetTicks(const TimeView& view, f64 width, f64 step, const TimeSignature& signature);
		f64 GetLabelStep(f64 pixelsPerBeat, const TimeSignature& signature);
		f64 GetTickStep(f64 pixelsPerBeat, const TimeSignature& signature);
		std::string FormatLabel(f64 beat, const TimeSignature& signature);
	}
}
