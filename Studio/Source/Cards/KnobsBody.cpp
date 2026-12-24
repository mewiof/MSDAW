#include "Cards/KnobsBody.h"

#include "DSP/Math.h"
#include "Devices/DeviceTypes.h"
#include "Devices/Limiter.h"

#include <algorithm>
#include <format>

namespace daw {
	namespace {
		constexpr usize kInRow = 2;
		constexpr f32 kMeterDb = 24.0f;
	}

	KnobsBody::KnobsBody(Studio& studio, ElementHandle parent, const Device& device) : CardBody(studio, device.id) {
		const bool limits = device.type == "Limiter";
		const ElementHandle all = mKit.Box(parent, "row-top fill");
		const ElementHandle rows = mKit.Box(all, "column fill");
		ElementHandle row;
		const DeviceType* type = FindDeviceType(device.type);
		for (usize i = 0; type && i < type->params.size(); ++i) {
			if (i % kInRow == 0)
				row = mKit.Box(rows, "knob-row");
			AddControl(row, type->params[i].key);
		}
		if (limits)
			mMeter = std::make_unique<Meter>(mKit, all);
	}

	void KnobsBody::Update(const Device&) {
		if (!mMeter)
			return;
		const std::shared_ptr<LimiterMonitor> monitor = Watch<LimiterMonitor>();
		mMeter->Show(monitor ? monitor->TakeGain() : 1.0f, mStudio.GetSeconds());
	}

	void KnobsBody::Meter::Show(f32 gain, f64 seconds) {
		const f32 db = (f32)-dsp::GainToDb(gain);
		const f32 passed = (f32)std::min(seconds - mSeconds, 0.1);
		mSeconds = seconds;
		mDb = std::max(db, mDb - passed * 60.0f);
		if (db >= mHeldDb) {
			mHeldDb = db;
			mHeldUntil = seconds + 1.0;
		} else if (seconds > mHeldUntil) {
			mHeldDb = std::max(db, mHeldDb - passed * 24.0f);
		}
	}

	void KnobsBody::Meter::Draw(Painter& painter) {
		const f32 bottom = painter.GetHeight() - 16.0f;
		const ui::Rect well((painter.GetWidth() - 12.0f) / 2.0f, 0.0f, 12.0f, bottom);
		painter.Fill(well, theme::kMeterGround, theme::kRadius);
		const auto depth = [&](f32 db) { return std::min(db / kMeterDb, 1.0f) * well.h; };
		painter.Fill({well.x + 1.0f, 0.0f, well.w - 2.0f, depth(mDb)}, theme::kAccent, theme::kRadius);
		if (mHeldDb > 0.05f)
			painter.Horizontal(depth(mHeldDb), well.x + 1.0f, well.x + well.w - 1.0f, theme::kText);
		painter.Text({0.0f, bottom, painter.GetWidth(), 16.0f}, std::format("{:.1f}", mHeldDb > 0.05f ? -mHeldDb : 0.0f), {.size = theme::kFontCaption, .paint = theme::kTextMuted}, Align::Center);
	}
}
