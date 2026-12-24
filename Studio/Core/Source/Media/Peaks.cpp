#include "Media/Peaks.h"

#include <cmath>

namespace daw {
	static Peak Scan(const f32* samples, usize from, usize to) {
		Peak peak = {samples[from], samples[from]};
		for (usize i = from + 1; i < to; ++i) {
			peak.low = std::min(peak.low, samples[i]);
			peak.high = std::max(peak.high, samples[i]);
		}
		return peak;
	}

	void PeakPyramid::Build(const f32* left, const f32* right, usize frames) {
		mFrames = frames;
		for (u32 channel = 0; channel < 2; ++channel) {
			const f32* samples = channel == 0 ? left : right;
			std::vector<Level>& levels = mLevels[channel];
			levels.clear();
			if (!samples || frames == 0)
				continue;
			Level& first = levels.emplace_back((frames + kFirstBin - 1) / kFirstBin);
			for (usize i = 0; i < first.size(); ++i)
				first[i] = Scan(samples, i * kFirstBin, std::min((i + 1) * kFirstBin, frames));
			while (levels.back().size() > kStep) {
				Level next((levels.back().size() + kStep - 1) / kStep);
				const Level& below = levels.back();
				for (usize i = 0; i < next.size(); ++i) {
					next[i] = below[i * kStep];
					for (usize k = i * kStep + 1; k < std::min((i + 1) * kStep, below.size()); ++k)
						next[i].Add(below[k]);
				}
				levels.push_back(std::move(next));
			}
		}
	}

	Peak PeakPyramid::Get(u32 channel, const f32* samples, f64 from, f64 to) const {
		if (mFrames == 0 || to <= 0.0 || from >= (f64)mFrames)
			return {};
		const std::vector<Level>& levels = mLevels[channel == 1 && !mLevels[1].empty() ? 1 : 0];
		const usize begin = std::min((usize)std::max(from, 0.0), mFrames - 1);
		const usize end = std::clamp((usize)std::ceil(std::min(to, (f64)mFrames)), begin + 1, mFrames);
		if (end - begin < kFirstBin * 2)
			return Scan(samples, begin, end);
		usize bin = kFirstBin;
		usize level = 0;
		while (level + 1 < levels.size() && bin * kStep * 2 <= end - begin) {
			bin *= kStep;
			++level;
		}
		const Level& bins = levels[level];
		Peak peak = bins[begin / bin];
		for (usize i = begin / bin + 1; i <= (end - 1) / bin; ++i)
			peak.Add(bins[i]);
		return peak;
	}
}
