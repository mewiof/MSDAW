#include "Devices/EQEight.h"

#include "DSP/Spectrum.h"

#include <array>

namespace daw {
	namespace {
		constexpr f64 kGlideMs = 20.0;
		constexpr f64 kSwitchMs = 10.0;
		constexpr std::array<f64, eqeight::kMaxSections> kButterworth = {0.50979558, 0.60134489, 0.89997622, 2.56291545};
		constexpr f64 kFlatQ = 0.7071;

		struct Shape {
			f64 gainDb = 0.0;
			f64 q = 0.71;
		};
	}

	namespace eqeight {
		bool UsesGain(u32 type) {
			return type == LowShelf || type == Bell || type == HighShelf;
		}
	}

	static f64 GetBandValue(std::span<const f64> values, u32 set, u32 band, eqeight::BandField field) {
		return values[eqeight::BandParam(set, band, field)];
	}

	static u32 GetBandType(std::span<const f64> values, u32 set, u32 band) {
		return (u32)std::lround(GetBandValue(values, set, band, eqeight::Type));
	}

	static Shape GetShape(std::span<const f64> values, u32 set, u32 band) {
		const u32 type = GetBandType(values, set, band);
		Shape shape;
		shape.q = GetBandValue(values, set, band, eqeight::Q);
		if (eqeight::UsesGain(type))
			shape.gainDb = GetBandValue(values, set, band, eqeight::Gain) * values[eqeight::Scale] / 100.0;
		if (type == eqeight::Bell && values[eqeight::AdaptQ] > 0.5)
			shape.q *= 1.0 + std::min(std::abs(shape.gainDb) / eqeight::kMaxGainDb, 1.0);
		return shape;
	}

	static __m128d MakeMask(bool first, bool second) {
		return _mm_castsi128_pd(_mm_set_epi64x(second ? -1 : 0, first ? -1 : 0));
	}

	static __m128d CrossOver(__m128d pair) {
		const __m128d swapped = _mm_shuffle_pd(pair, pair, 1);
		return _mm_unpacklo_pd(_mm_add_pd(pair, swapped), _mm_sub_pd(pair, swapped));
	}

	static u32 MakeSections(u32 type, f64 frequency, const Shape& shape, f64 rate, std::span<dsp::Biquad, eqeight::kMaxSections> out) {
		if (eqeight::UsesGain(type) && shape.gainDb == 0.0)
			return 0;
		switch (type) {
		case eqeight::LowCut48:
		case eqeight::HighCut48:
			for (u32 i = 0; i < eqeight::kMaxSections; ++i) {
				const f64 q = i + 1 == eqeight::kMaxSections ? kButterworth[i] * shape.q / kFlatQ : kButterworth[i];
				out[i] = type == eqeight::LowCut48 ? dsp::biquad::MakeHighPass(frequency, q, rate) : dsp::biquad::MakeLowPass(frequency, q, rate);
			}
			return eqeight::kMaxSections;
		case eqeight::LowCut12:
			out[0] = dsp::biquad::MakeHighPass(frequency, shape.q, rate);
			break;
		case eqeight::HighCut12:
			out[0] = dsp::biquad::MakeLowPass(frequency, shape.q, rate);
			break;
		case eqeight::LowShelf:
			out[0] = dsp::biquad::MakeLowShelf(frequency, shape.q, shape.gainDb, rate);
			break;
		case eqeight::HighShelf:
			out[0] = dsp::biquad::MakeHighShelf(frequency, shape.q, shape.gainDb, rate);
			break;
		case eqeight::Notch:
			out[0] = dsp::biquad::MakeNotch(frequency, shape.q, rate);
			break;
		default:
			out[0] = dsp::biquad::MakeBell(frequency, shape.q, shape.gainDb, rate);
			break;
		}
		return 1;
	}

	namespace eqeight {
		void GetResponseDb(std::span<const f64> values, u32 set, u32 band, f64 rate, std::span<const f64> frequencies, std::span<f32> outDb) {
			std::array<dsp::Biquad, kBands * kMaxSections> sections;
			usize count = 0;
			for (u32 i = 0; i < kBands; ++i) {
				if ((band != kAllBands && band != i) || GetBandValue(values, set, i, On) < 0.5)
					continue;
				const std::span<dsp::Biquad, kMaxSections> out(sections.data() + count, kMaxSections);
				count += MakeSections(GetBandType(values, set, i), GetBandValue(values, set, i, Frequency), GetShape(values, set, i), rate, out);
			}
			const f64 gainDb = band == kAllBands ? values[OutputGain] : 0.0;
			for (usize i = 0; i < frequencies.size(); ++i)
				outDb[i] = (f32)(gainDb + dsp::biquad::GetResponseDb({sections.data(), count}, frequencies[i], rate));
		}
	}

	u32 EQEightProcessor::GetLatency(const Device& device) const {
		return device.values[eqeight::Oversample] > 0.5 ? dsp::Halfband::kLatency : 0;
	}

	void EQEightProcessor::ResetState() {
		mMemory = {};
		for (u32 channel = 0; channel < 2; ++channel) {
			mUp[channel].Reset();
			mDown[channel].Reset();
		}
		mAudition = {};
	}

	void EQEightProcessor::Design(Band& band) {
		band.sectionCount = MakeSections(band.type, band.frequency, {band.gainDb, band.q}, GetFilterRate(), band.sections);
	}

	void EQEightProcessor::Forget(u32 set, u32 index) {
		const __m128d keep = MakeMask(GetSet(0) != set, GetSet(1) != set);
		for (u32 section = 0; section < eqeight::kMaxSections; ++section) {
			mMemory[index].z1[section] = _mm_and_pd(mMemory[index].z1[section], keep);
			mMemory[index].z2[section] = _mm_and_pd(mMemory[index].z2[section], keep);
		}
	}

	void EQEightProcessor::UpdateValues(bool snap) {
		const f32 gain = (f32)dsp::DbToGain(Get(eqeight::OutputGain));
		if (snap)
			mGain.Snap(gain);
		else
			mGain.Aim(gain, kControlFrames);
		const bool oversample = IsOn(eqeight::Oversample);
		const u32 mode = GetIndex(eqeight::Mode);
		const bool restart = oversample != mOversample || mode != mMode;
		mOversample = oversample;
		mMode = mode;
		if (restart)
			ResetState();
		for (u32 set = 0; set < eqeight::kSets; ++set) {
			for (u32 index = 0; index < eqeight::kBands; ++index) {
				const u32 bit = 1u << (set * eqeight::kBands + index);
				if (Glide(set, index, snap || restart || (set == 1 && mode == eqeight::Stereo)))
					mGliding |= bit;
				else
					mGliding &= ~bit;
			}
		}
	}

	bool EQEightProcessor::Glide(u32 set, u32 index, bool snap) {
		Band& band = mBands[set][index];
		const bool on = GetBandValue(GetValues(), set, index, eqeight::On) > 0.5;
		const u32 type = GetBandType(GetValues(), set, index);
		const f64 frequency = GetBandValue(GetValues(), set, index, eqeight::Frequency);
		const Shape shape = GetShape(GetValues(), set, index);
		const u32 fade = (u32)(kSwitchMs * 0.001 * GetRate());

		const bool silent = !band.mix.IsMoving() && band.mix.GetTarget() == 0.0f;
		if (snap || silent) {
			const bool fresh = band.type != type || silent;
			band.type = type;
			band.frequency = frequency;
			band.gainDb = shape.gainDb;
			band.q = shape.q;
			if (fresh)
				Forget(set, index);
			Design(band);
			if (snap)
				band.mix.Snap(on ? 1.0f : 0.0f);
			else
				band.mix.Aim(on ? 1.0f : 0.0f, fade);
			return false;
		}
		band.mix.Aim(on && band.type == type ? 1.0f : 0.0f, fade);
		if (band.type != type)
			return true;

		const f64 step = dsp::OnePoleStep(kGlideMs, GetRate() / kControlFrames);
		const f64 octaves = std::log(frequency / band.frequency);
		const bool arrived = std::abs(octaves) < 1e-4 && std::abs(shape.gainDb - band.gainDb) < 1e-3 && std::abs(shape.q - band.q) < 1e-3;
		const bool moved = band.frequency != frequency || band.gainDb != shape.gainDb || band.q != shape.q;
		band.frequency = arrived ? frequency : band.frequency * std::exp(octaves * step);
		band.gainDb = arrived ? shape.gainDb : band.gainDb + (shape.gainDb - band.gainDb) * step;
		band.q = arrived ? shape.q : band.q + (shape.q - band.q) * step;
		if (moved)
			Design(band);
		return !arrived;
	}

	void EQEightProcessor::RunBands(__m128d* signal, u32 count, u32 perFrame) {
		std::array<dsp::BiquadPair, eqeight::kBands * eqeight::kMaxSections> row;
		u32 length = 0;
		const auto visit = [&](const auto& act) {
			u32 at = 0;
			for (u32 index = 0; index < eqeight::kBands; ++index) {
				const Band& first = mBands[0][index];
				const Band& second = mBands[GetSet(1)][index];
				const u32 firstCount = first.IsHeard() ? first.sectionCount : 0;
				const u32 secondCount = second.IsHeard() ? second.sectionCount : 0;
				for (u32 section = 0; section < std::max(firstCount, secondCount); ++section) {
					__m128d& z1 = mMemory[index].z1[section];
					__m128d& z2 = mMemory[index].z2[section];
					// a channel without this section passes audio, what its last filter left would click
					const __m128d keep = MakeMask(section < firstCount, section < secondCount);
					z1 = _mm_and_pd(z1, keep);
					z2 = _mm_and_pd(z2, keep);
					act(at++, section < firstCount ? first.sections[section] : dsp::Biquad(), section < secondCount ? second.sections[section] : dsp::Biquad(), z1, z2);
				}
			}
			length = at;
		};
		visit([&](u32 at, const dsp::Biquad& first, const dsp::Biquad& second, const __m128d& z1, const __m128d& z2) {
			row[at] = dsp::BiquadPair(first, second);
			row[at].z1 = z1;
			row[at].z2 = z2;
		});
		for (u32 i = 0; i < count * perFrame; ++i) {
			__m128d sample = signal[i];
			for (u32 at = 0; at < length; ++at)
				sample = row[at].Run(sample);
			signal[i] = sample;
		}
		visit([&](u32 at, const dsp::Biquad&, const dsp::Biquad&, __m128d& z1, __m128d& z2) {
			z1 = row[at].z1;
			z2 = row[at].z2;
		});
	}

	void EQEightProcessor::RunFading(__m128d* signal, u32 count, u32 perFrame) {
		for (u32 index = 0; index < eqeight::kBands; ++index) {
			Band& first = mBands[0][index];
			Band& second = mBands[GetSet(1)][index];
			const u32 sections = std::max(first.IsHeard() ? first.sectionCount : 0, second.IsHeard() ? second.sectionCount : 0);
			std::array<dsp::BiquadPair, eqeight::kMaxSections> row;
			for (u32 section = 0; section < sections; ++section) {
				row[section] = dsp::BiquadPair(section < first.sectionCount ? first.sections[section] : dsp::Biquad(), section < second.sectionCount ? second.sections[section] : dsp::Biquad());
				row[section].z1 = mMemory[index].z1[section];
				row[section].z2 = mMemory[index].z2[section];
			}
			for (u32 frame = 0; frame < count; ++frame) {
				const f64 firstMix = first.mix.Next();
				const __m128d mix = _mm_setr_pd(firstMix, &second == &first ? firstMix : (f64)second.mix.Next());
				for (u32 i = frame * perFrame; i < (frame + 1) * perFrame; ++i) {
					__m128d filtered = signal[i];
					for (u32 section = 0; section < sections; ++section)
						filtered = row[section].Run(filtered);
					signal[i] = _mm_add_pd(signal[i], _mm_mul_pd(_mm_sub_pd(filtered, signal[i]), mix));
				}
			}
			for (u32 section = 0; section < sections; ++section) {
				mMemory[index].z1[section] = row[section].z1;
				mMemory[index].z2[section] = row[section].z2;
			}
		}
	}

	void EQEightProcessor::Audition(ProcessContext& context, u32 begin, u32 end, u32 target) {
		const u32 set = target / eqeight::kBands;
		const u32 band = target % eqeight::kBands;
		const f64 q = std::max(GetBandValue(GetValues(), set, band, eqeight::Q), 2.0);
		const dsp::Biquad filter = dsp::biquad::MakeBandPass(GetBandValue(GetValues(), set, band, eqeight::Frequency), q, GetRate());
		for (u32 i = begin; i < end; ++i) {
			const f64 gain = mGain.Next();
			context.left[i] = (f32)(mAudition[0][1].Run(filter, mAudition[0][0].Run(filter, context.left[i])) * gain);
			context.right[i] = (f32)(mAudition[1][1].Run(filter, mAudition[1][0].Run(filter, context.right[i])) * gain);
		}
	}

	void EQEightProcessor::Render(ProcessContext& context, u32 begin, u32 end) {
		const i32 audition = mMonitor->audition.load(std::memory_order_relaxed);
		if (audition >= 0) {
			Audition(context, begin, end, (u32)audition);
		} else {
			const bool sides = mMode == eqeight::MidSide;
			const u32 perFrame = mOversample ? 2 : 1;
			__m128d signal[2 * kBlockFrames];
			for (u32 at = begin; at < end;) {
				u32 count = end - at;
				if (mGliding != 0) {
					if (mUntilGlide == 0) {
						mUntilGlide = kControlFrames;
						for (u32 bits = mGliding, index = 0; bits != 0; bits >>= 1, ++index) {
							if ((bits & 1) && !Glide(index / eqeight::kBands, index % eqeight::kBands, false))
								mGliding &= ~(1u << index);
						}
					}
					count = std::min(count, mUntilGlide);
					mUntilGlide -= count;
				}
				for (u32 i = 0; i < count; ++i) {
					__m128d sample = _mm_setr_pd(context.left[at + i], context.right[at + i]);
					if (sides)
						sample = _mm_mul_pd(CrossOver(sample), _mm_set1_pd(0.5));
					if (!mOversample) {
						signal[i] = sample;
						continue;
					}
					alignas(16) f64 channels[2];
					alignas(16) f64 first[2];
					alignas(16) f64 second[2];
					_mm_store_pd(channels, sample);
					for (u32 channel = 0; channel < 2; ++channel)
						mUp[channel].Up(channels[channel], first[channel], second[channel]);
					signal[2 * i] = _mm_load_pd(first);
					signal[2 * i + 1] = _mm_load_pd(second);
				}
				bool fading = false;
				for (const auto& set : mBands) {
					for (const Band& band : set)
						fading |= band.mix.IsMoving();
				}
				if (fading)
					RunFading(signal, count, perFrame);
				else
					RunBands(signal, count, perFrame);
				for (u32 i = 0; i < count; ++i) {
					__m128d sample = signal[i];
					if (mOversample) {
						alignas(16) f64 first[2];
						alignas(16) f64 second[2];
						_mm_store_pd(first, signal[2 * i]);
						_mm_store_pd(second, signal[2 * i + 1]);
						sample = _mm_setr_pd(mDown[0].Down(first[0], second[0]), mDown[1].Down(first[1], second[1]));
					}
					if (sides)
						sample = CrossOver(sample);
					alignas(16) f64 out[2];
					_mm_store_pd(out, _mm_mul_pd(sample, _mm_set1_pd(mGain.Next())));
					context.left[at + i] = (f32)out[0];
					context.right[at + i] = (f32)out[1];
				}
				at += count;
			}
		}
		if (begin == 0)
			mTapped = mMonitor->IsWatched();
		if (mTapped)
			mMonitor->output.Write(context.left + begin, context.right + begin, end - begin);
	}

	void EQReadout::Refresh(const EQMonitor& monitor, f64 rate, f64 seconds) {
		constexpr f64 kFallMs = 90.0;
		std::vector<f32> audio[2] = {std::vector<f32>(kTransform), std::vector<f32>(kTransform)};
		monitor.output.Read(audio[0].data(), audio[1].data(), kTransform, monitor.output.GetEnd());
		std::vector<f32> parts[4];
		for (std::vector<f32>& part : parts)
			part.resize(kTransform / 2 + 1);
		const dsp::spectrum::Bins bins[2] = {{parts[0], parts[1]}, {parts[2], parts[3]}};
		dsp::spectrum::TransformPair(mTransform, audio[0], audio[1], bins[0], bins[1]);
		std::vector<f32> levels[2] = {std::vector<f32>(kPoints), std::vector<f32>(kPoints)};
		for (usize channel = 0; channel < 2; ++channel)
			dsp::spectrum::FoldToAxis(bins[channel], rate, eqeight::kMinFrequency, eqeight::kMaxFrequency, levels[channel]);
		const f32 fall = dsp::OnePoleStep(kFallMs, 1.0 / std::max(seconds, 1e-4));
		for (usize point = 0; point < kPoints; ++point) {
			const f32 level = std::max(levels[0][point], levels[1][point]);
			f32& shown = mSpectrum[point];
			shown = level > shown ? level : shown + (level - shown) * fall;
		}
	}
}
