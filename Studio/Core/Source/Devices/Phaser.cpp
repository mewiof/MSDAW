#include "Devices/Phaser.h"

#include <complex>

namespace daw {
	namespace {
		constexpr f64 kLFOOctaves = 0.89;
		constexpr f64 kEnvelopeOctaves = 2.0;
		constexpr f64 kMaxLoopGain = 0.58;
		constexpr f64 kFeedbackEnd = 0.99;
		constexpr f64 kMinColorQ = 0.40;
		constexpr f64 kMaxColorQ = 3.30;
		constexpr f64 kSpaceQ = 0.70;
		constexpr u32 kModulationFrames = 16;

		struct Allpass {
			f64 c1 = 0.0;
			f64 c2 = 0.0;
		};
	}

	static bool IsSpace(std::span<const f64> values) {
		return values[phaser::Spacing] > 0.5;
	}

	static f64 GetSectionQ(std::span<const f64> values) {
		return IsSpace(values) ? kSpaceQ : kMinColorQ * std::pow(kMaxColorQ / kMinColorQ, values[phaser::Color] / 100.0);
	}

	static f64 GetLoopGain(std::span<const f64> values) {
		return kMaxLoopGain * values[phaser::Feedback] / kFeedbackEnd;
	}

	static Allpass MakeAllpass(f64 frequency, f64 q, f64 rate) {
		const f64 k = std::tan(dsp::kPi * frequency / rate);
		const f64 damping = k / q;
		const f64 scale = 1.0 / (1.0 + damping + k * k);
		return {2.0 * (k * k - 1.0) * scale, (1.0 - damping + k * k) * scale};
	}

	namespace phaser {
		u32 GetSectionFrequencies(std::span<const f64> values, f64 center, f64 rate, std::span<f64, kMaxPoles> out) {
			const u32 count = (u32)std::lround(values[Poles]);
			for (u32 i = 0; i < count; ++i) {
				const f64 frequency = IsSpace(values) ? center * (i + 1) : center;
				out[i] = std::clamp(frequency, 10.0, rate * 0.45);
			}
			return count;
		}

		void GetResponseDb(std::span<const f64> values, f64 rate, std::span<const f64> frequencies, std::span<f32> outDb) {
			std::array<f64, kMaxPoles> centers;
			std::array<Allpass, kMaxPoles> sections;
			const u32 count = GetSectionFrequencies(values, values[Frequency], rate, centers);
			for (u32 i = 0; i < count; ++i)
				sections[i] = MakeAllpass(centers[i], GetSectionQ(values), rate);
			const f64 feedback = GetLoopGain(values);
			const f64 wet = values[DryWet] / 100.0;
			for (usize i = 0; i < frequencies.size(); ++i) {
				const std::complex<f64> z1 = std::polar(1.0, -dsp::kTau * frequencies[i] / rate);
				const std::complex<f64> z2 = z1 * z1;
				std::complex<f64> chain = 1.0;
				for (u32 section = 0; section < count; ++section) {
					const Allpass& c = sections[section];
					chain *= (c.c2 + c.c1 * z1 + z2) / (1.0 + c.c1 * z1 + c.c2 * z2);
				}
				const std::complex<f64> looped = chain / (1.0 - feedback * z1 * chain);
				outDb[i] = (f32)dsp::GainToDb(std::abs((1.0 - wet) + wet * 0.5 * (1.0 + looped)));
			}
		}

		f32 GetShape(u32 shape, f64 phase) {
			const f32 t = (f32)dsp::Wrap(phase);
			switch (shape) {
			case Sine:
				return std::sin(t * (f32)dsp::kTau);
			case Triangle:
				return t < 0.5f ? t * 4.0f - 1.0f : 3.0f - t * 4.0f;
			case Saw:
				return 1.0f - t * 2.0f;
			case Square:
				return t < 0.5f ? 1.0f : -1.0f;
			default:
				return 0.0f;
			}
		}
	}

	void PhaserProcessor::UpdateValues(bool snap) {
		mSectionCount = GetIndex(phaser::Poles);
		mAttackStep = dsp::OnePoleStep(Get(phaser::EnvelopeAttack), GetRate());
		mReleaseStep = dsp::OnePoleStep(Get(phaser::EnvelopeRelease), GetRate());
		const f32 feedback = (f32)GetLoopGain(GetValues());
		const f32 wet = Get(phaser::DryWet) / 100.0f;
		if (snap) {
			mFeedback.Snap(feedback);
			mWet.Snap(wet);
		} else {
			mFeedback.Aim(feedback, kControlFrames);
			mWet.Aim(wet, kControlFrames);
		}
	}

	void PhaserProcessor::ResetState() {
		mRandom = dsp::Random();
		mChannels = {};
		mEnvelope = 0.0f;
		mUntilModulation = 0;
	}

	void PhaserProcessor::Modulate(Channel& channel, u32 index) {
		const bool spinning = GetIndex(phaser::LFOStereo) == phaser::StereoSpin && !IsOn(phaser::LFOSync);
		const f64 phase = channel.phase + (index == 1 && !spinning ? Get(phaser::LFOPhase) / 360.0 : 0.0);
		const u32 shape = GetIndex(phaser::LFOShape);
		f32 swing = phaser::GetShape(shape, phase);
		if (shape == phaser::Random) {
			const i64 cycle = (i64)std::floor(phase);
			if (cycle != channel.randomCycle) {
				channel.randomCycle = cycle;
				channel.random = mRandom.Next() * 2.0f - 1.0f;
			}
			swing = channel.random;
		}
		const f64 octaves = Get(phaser::EnvelopeAmount) / 100.0 * kEnvelopeOctaves * mEnvelope + Get(phaser::LFOAmount) / 100.0 * kLFOOctaves * swing;
		const f64 center = std::clamp(GetValues()[phaser::Frequency] * std::exp2(octaves), phaser::kMinFrequency, phaser::kMaxFrequency);
		std::array<f64, phaser::kMaxPoles> frequencies;
		phaser::GetSectionFrequencies(GetValues(), center, GetRate(), frequencies);
		const f64 q = GetSectionQ(GetValues());
		Allpass allpass = MakeAllpass(frequencies[0], q, GetRate());
		for (u32 i = 0; i < mSectionCount; ++i) {
			if (i > 0 && frequencies[i] != frequencies[i - 1])
				allpass = MakeAllpass(frequencies[i], q, GetRate());
			channel.sections[i].c1 = (f32)allpass.c1;
			channel.sections[i].c2 = (f32)allpass.c2;
		}
		mMonitor->frequency[index].store((f32)center, std::memory_order_relaxed);
	}

	f32 PhaserProcessor::Run(Channel& channel, f32 input) {
		f32 value = input;
		for (u32 i = 0; i < mSectionCount; ++i) {
			Section& s = channel.sections[i];
			const f32 output = s.c2 * (value - s.y2) + s.c1 * (s.x1 - s.y1) + s.x2;
			s.x2 = s.x1;
			s.x1 = value;
			s.y2 = s.y1;
			s.y1 = output;
			value = output;
		}
		channel.feedback = value;
		return value;
	}

	void PhaserProcessor::Render(ProcessContext& context, u32 begin, u32 end) {
		const bool synced = IsOn(phaser::LFOSync);
		const f64 divisionBeats = kDivisionBeats[GetIndex(phaser::LFODivision)];
		const f64 cycles = synced ? context.play.bpm / 60.0 / divisionBeats : GetValues()[phaser::LFORate];
		const bool spinning = GetIndex(phaser::LFOStereo) == phaser::StereoSpin && !synced;
		const f64 steps[2] = {cycles / GetRate(), cycles / GetRate() * (spinning ? 1.0 + std::clamp(Get(phaser::LFOSpin) / 100.0, -0.9, 0.9) : 1.0)};
		if (synced && context.play.playing) {
			for (Channel& channel : mChannels)
				channel.phase = (context.play.beat + begin * context.play.GetBeatsPerFrame()) / divisionBeats;
		}
		for (u32 i = begin; i < end; ++i) {
			const f32 dry[2] = {context.left[i], context.right[i]};
			const f32 peak = std::min(std::max(std::abs(dry[0]), std::abs(dry[1])), 1.0f);
			mEnvelope += (peak - mEnvelope) * (peak > mEnvelope ? mAttackStep : mReleaseStep);
			if (mUntilModulation == 0) {
				mUntilModulation = kModulationFrames;
				Modulate(mChannels[0], 0);
				Modulate(mChannels[1], 1);
			}
			--mUntilModulation;
			const f32 feedback = mFeedback.Next();
			const f32 wet = mWet.Next();
			f32* const out[2] = {&context.left[i], &context.right[i]};
			for (u32 c = 0; c < 2; ++c) {
				const f32 chain = Run(mChannels[c], dry[c] + feedback * mChannels[c].feedback);
				*out[c] = dry[c] + wet * (0.5f * (dry[c] + chain) - dry[c]);
				mChannels[c].phase += steps[c];
			}
		}
		mMonitor->envelope.store(mEnvelope, std::memory_order_relaxed);
	}
}
