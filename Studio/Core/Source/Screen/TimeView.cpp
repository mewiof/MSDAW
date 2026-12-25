#include "Screen/TimeView.h"

#include <algorithm>
#include <cmath>

namespace daw {
	static constexpr f64 kLabelWidth = 46.0;
	static constexpr f64 kFinestLabel = 0.25;
	static constexpr f64 kTicksPerLabel = 4.0;

	void TimeView::Zoom(f64 x, f64 factor, f64 minimum, f64 maximum) {
		const f64 held = ToBeat(x);
		pixelsPerBeat = std::clamp(pixelsPerBeat * factor, minimum, maximum);
		beat = std::max(held - x / pixelsPerBeat, 0.0);
	}

	f64 TimeView::Follow(f64 playhead, f64 width, bool continuous) const {
		const f64 shown = width / pixelsPerBeat;
		if (continuous)
			return std::max(playhead - shown * 0.5, 0.0);
		if (playhead >= beat && playhead < beat + shown)
			return beat;
		return playhead < beat + shown * 2.0 && playhead >= beat ? beat + shown : std::max(playhead - shown * 0.1, 0.0);
	}

	f64 TimeView::Reveal(f64 from, f64 to, f64 width) const {
		const f64 shown = width / pixelsPerBeat;
		if (from < beat || to - from > shown)
			return std::max(from, 0.0);
		return to > beat + shown ? std::max(to - shown, 0.0) : beat;
	}

	f64 screen::GetEdgeSpeed(f64 at, f64 size) {
		constexpr f64 kGain = 12.0;
		constexpr f64 kFastest = 2400.0;
		const f64 beyond = at < 0.0 ? at : at > size ? at - size : 0.0;
		return std::clamp(beyond * kGain, -kFastest, kFastest);
	}

	f64 ScrollBar::GetThumbLength() const {
		return total > 0.0 ? std::clamp(length * shown / total, std::min(kMinThumb, length), length) : length;
	}

	f64 ScrollBar::GetThumb() const {
		return IsNeeded() ? start + (length - GetThumbLength()) * std::clamp(position / (total - shown), 0.0, 1.0) : start;
	}

	f64 ScrollBar::ToPosition(f64 thumb) const {
		const f64 way = length - GetThumbLength();
		return IsNeeded() && way > 0.0 ? std::clamp((thumb - start) / way, 0.0, 1.0) * (total - shown) : 0.0;
	}

	std::vector<GridTick> screen::GetTicks(const TimeView& view, f64 width, f64 step, const TimeSignature& signature) {
		constexpr f64 kClosest = 5.0;
		const auto thin = [&](f64 cell) {
			while (cell * view.pixelsPerBeat < kClosest)
				cell *= 2.0;
			return cell;
		};
		std::vector<GridTick> ticks;
		const f64 end = view.ToBeat(width);
		const auto add = [&](f64 cell, bool bars) {
			const f64 first = std::max(std::floor(view.beat / cell), 0.0);
			const u32 most = (u32)std::max(width / kClosest, 0.0) + 2;
			for (u32 i = 0; i < most && (first + i) * cell <= end; ++i) {
				const f64 beat = (first + i) * cell;
				const grid::Mark mark = grid::GetMark(beat, signature);
				if ((mark == grid::Mark::Bar) == bars)
					ticks.push_back({beat, mark});
			}
		};
		const f64 bar = signature.GetBeatsPerBar();
		const f64 bars = thin(step > bar && grid::GetMark(step, signature) == grid::Mark::Bar ? step : bar);
		if (const f64 cells = thin(step); cells != bars)
			add(cells, false);
		add(bars, true);
		return ticks;
	}

	f64 screen::GetLabelStep(f64 pixelsPerBeat, const TimeSignature& signature) {
		return std::max(grid::AdaptiveStep(pixelsPerBeat, signature, kLabelWidth), kFinestLabel);
	}

	f64 screen::GetTickStep(f64 pixelsPerBeat, const TimeSignature& signature) {
		return std::max(grid::AdaptiveStep(pixelsPerBeat, signature, kLabelWidth / kTicksPerLabel), kFinestLabel / kTicksPerLabel);
	}

	std::string screen::FormatLabel(f64 beat, const TimeSignature& signature) {
		std::string text = grid::FormatPosition(beat, signature);
		const grid::Mark mark = grid::GetMark(beat, signature);
		if (mark != grid::Mark::Part)
			text.resize(mark == grid::Mark::Bar ? text.find('.') : text.rfind('.'));
		return text;
	}
}
