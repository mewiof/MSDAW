#include "Engine/Metronome.h"

#include "DSP/Math.h"
#include "Engine/Plan.h"
#include "Engine/Timeline.h"

namespace daw {
	namespace {
		constexpr f64 kBarPitch = 1600.0;
		constexpr f64 kBeatPitch = 1000.0;
		constexpr f32 kLoudness = 0.35f;
		constexpr f64 kDecaySeconds = 0.012;
		constexpr f32 kSilence = 1e-4f;
	}

	void Metronome::Play(f64 sampleRate, u32 from, u32 to, f32* left, f32* right) {
		if (mLevel < kSilence)
			return;
		const f32 decay = (f32)std::exp(-1.0 / (kDecaySeconds * sampleRate));
		for (u32 i = from; i < to; ++i) {
			const f32 click = mLevel * (f32)std::sin(dsp::kTau * mPhase);
			left[i] += click;
			right[i] += click;
			mLevel *= decay;
			mPhase += mPitch / sampleRate;
		}
	}

	void Metronome::Render(const RenderPlan& plan, const Timeline& timeline, u64 clock, f32* left, f32* right) {
		const TimeSignature signature = plan.project->signature;
		const f64 unit = 4.0 / signature.denominator;
		const u64 heard = clock - plan.latency;
		timeline.ForEach(heard, kBlockFrames, [&](const TimelineEntry& entry, u32 from, u32 to) {
			u32 at = from;
			if (entry.playing) {
				const i64 first = entry.GetFrame(heard + from);
				const i64 last = first + (to - from);
				i64 count = (i64)std::floor(plan.tempo->GetBeatAtFrame(first, plan.sampleRate) / unit) - 1;
				for (;; ++count) {
					const i64 frame = plan.tempo->GetFrame((f64)count * unit, plan.sampleRate);
					if (frame >= last)
						break;
					if (count < 0 || frame < first)
						continue;
					const u32 hit = from + (u32)(frame - first);
					Play(plan.sampleRate, at, hit, left, right);
					at = hit;
					mPitch = count % signature.numerator == 0 ? kBarPitch : kBeatPitch;
					mPhase = 0.0;
					mLevel = kLoudness;
				}
			}
			Play(plan.sampleRate, at, to, left, right);
		});
	}
}
