#include "Views/LevelMeter.h"

#include <algorithm>
#include <cmath>

namespace daw {
	namespace {
		constexpr f32 kRange = 60.0f;
		constexpr f32 kFall = 0.6f;
		constexpr f64 kClipSeconds = 1.5;

		f32 ToMeter(f32 peak) {
			return peak > 0.0f ? std::clamp(1.0f + 20.0f * std::log10(peak) / kRange, 0.0f, 1.0f) : 0.0f;
		}
	}

	void LevelMeter::Update(const std::array<f32, 2>& peaks, f64 seconds) {
		const f32 fall = (f32)std::clamp(seconds - mSeconds, 0.0, 0.1) * kFall;
		mSeconds = seconds;
		for (usize channel = 0; channel < 2; ++channel) {
			mLevels[channel] = std::max(ToMeter(peaks[channel]), mLevels[channel] - fall);
			if (peaks[channel] > 1.0f)
				mClipped[channel] = seconds;
		}
	}

	void LevelMeter::Draw(Painter& painter, const ui::Rect& area) const {
		painter.Fill({area.x - 1.0f, area.y, area.w + 2.0f, area.h}, theme::kMeterGround);
		constexpr f32 kGap = 1.0f;
		const f32 lane = (area.w - kGap) / 2.0f;
		constexpr f32 kMiddle = 1.0f - 12.0f / kRange;
		constexpr f32 kHigh = 1.0f - 3.0f / kRange;
		for (usize channel = 0; channel < 2; ++channel) {
			const f32 x = area.x + (f32)channel * (lane + kGap);
			const f32 level = mLevels[channel];
			const auto part = [&](f32 from, f32 to, Paint paint) {
				if (level > from)
					painter.Column(x, lane, area.y + area.h * (1.0f - std::min(level, to)), area.y + area.h * (1.0f - from), paint);
			};
			part(0.0f, kMiddle, theme::kMeterLow);
			part(kMiddle, kHigh, theme::kMeterMiddle);
			part(kHigh, 1.0f, theme::kMeterHigh);
			if (mSeconds - mClipped[channel] < kClipSeconds)
				painter.Fill({x, area.y, lane, 3.0f}, theme::kMeterHigh);
		}
	}
}
