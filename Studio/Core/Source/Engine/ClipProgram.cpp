#include "Engine/ClipProgram.h"

#include "DSP/Math.h"

namespace daw {
	FileMap::FileMap(const Clip& clip, std::shared_ptr<const TempoMap> tempo, f64 sampleRate, u32 fileRate) : mRate(sampleRate) {
		const AudioClip& audio = *clip.GetAudio();
		mStart = (f64)tempo->GetFrame(clip.start, sampleRate);
		mOrigin = audio.offset * fileRate;
		mStartBeat = clip.start;
		if (!audio.warp.enabled) {
			mSpeed = fileRate / sampleRate * audio.GetPitchRatio();
			if (mSpeed == 1.0)
				mOrigin = std::round(mOrigin);
			return;
		}
		mFramesPerBeat = fileRate / clips::GetBeatAfter(audio, *tempo, 0.0, 1.0);
		mSpeed = mFramesPerBeat * tempo->GetBPM(clip.start) / 60.0 / sampleRate;
		if (!tempo->IsConstant())
			mTempo = std::move(tempo);
	}

	f64 FileMap::GetPosition(f64 frame) const {
		if (IsLinear())
			return mOrigin + (frame - mStart) * mSpeed;
		return mOrigin + (mTempo->GetBeat(frame / mRate) - mStartBeat) * mFramesPerBeat;
	}

	f64 FileMap::GetFrame(f64 position) const {
		if (IsLinear())
			return mStart + (position - mOrigin) / mSpeed;
		return mTempo->GetSeconds(mStartBeat + (position - mOrigin) / mFramesPerBeat) * mRate;
	}

	f64 FileMap::GetSpeed(f64 frame) const {
		if (IsLinear())
			return mSpeed;
		return mFramesPerBeat * mTempo->GetBPM(mTempo->GetBeat(frame / mRate)) / 60.0 / mRate;
	}

	dsp::StretchSource AudioProgram::GetSource() const {
		dsp::StretchSource source;
		source.left = sample->GetLeft();
		source.right = sample->GetRight();
		source.frames = sample->GetFrames();
		source.reversed = reversed;
		source.kernel = kernel.get();
		if (!reversed)
			source.onsets = sample->onsets;
		return source;
	}

	bool AudioProgram::ContinuesInto(const AudioProgram& next, i64 boundary) const {
		if (sample != next.sample || kernel != next.kernel || reversed != next.reversed || stretched != next.stretched || gain != next.gain)
			return false;
		if (stretched && (stretch.method != next.stretch.method || stretch.readStep != next.stretch.readStep || stretch.grainFrames != next.stretch.grainFrames))
			return false;
		const auto meets = [&](f64 frame, f64 tolerance) { return std::abs(map.GetPosition(frame) - next.map.GetPosition(frame)) <= tolerance * std::max(map.GetSpeed(frame), 1.0); };
		return meets((f64)boundary, 1.5) && meets((f64)boundary + 48000.0, 2.5);
	}

	namespace programs {
		static dsp::StretchSettings GetStretch(const AudioClip& audio, f64 sampleRate, u32 fileRate) {
			using Method = dsp::StretchSettings::Method;
			const Warp& warp = audio.warp;
			const f64 perMs = sampleRate * 0.001;
			dsp::StretchSettings settings;
			settings.sampleRate = sampleRate;
			settings.pitchRatio = audio.GetPitchRatio();
			settings.readStep = fileRate / sampleRate * settings.pitchRatio;
			settings.grainFrames = warp.grainMs * perMs;
			switch (warp.mode) {
			case WarpMode::Beats:
				settings.method = Method::Aligned;
				settings.grainFrames = 55.0 * perMs;
				settings.overlap = 2;
				settings.fade = std::max((f64)warp.envelope, 0.05);
				settings.drift = 100.0 * perMs;
				settings.reach = 8.0 * perMs;
				break;
			case WarpMode::Texture:
				settings.method = Method::Scattered;
				settings.overlap = 2;
				settings.reach = settings.grainFrames * 0.5 * warp.fluctuation;
				break;
			case WarpMode::Complex:
			case WarpMode::ComplexPro:
				settings.method = Method::Spectral;
				settings.formants = warp.mode == WarpMode::ComplexPro ? warp.formants : 0.0;
				break;
			default:
				settings.method = Method::Aligned;
				settings.overlap = 4;
				settings.reach = settings.grainFrames / 8.0;
				settings.drift = settings.reach;
				break;
			}
			return settings;
		}

		static std::unique_ptr<AudioProgram> MakeAudio(const Clip& clip, const ClipProgram& place, const Ref<Sample>& sample, const std::shared_ptr<const TempoMap>& tempo, f64 sampleRate) {
			const AudioClip& audio = *clip.GetAudio();
			auto program = std::make_unique<AudioProgram>();
			program->sample = sample;
			program->map = FileMap(clip, tempo, sampleRate, sample->rate);
			program->reversed = audio.reversed;
			program->stretched = audio.IsStretched();
			program->gain = (f32)dsp::DbToGain(audio.gainDb);
			const auto frame = [&](f64 beat) { return tempo->GetFrame(beat, sampleRate); };
			program->fadeIn = std::min(frame(clip.start + audio.fadeIn) - place.start, place.end - place.start);
			program->fadeOut = std::min(place.end - frame(clips::GetEnd(clip, *tempo) - audio.fadeOut), place.end - place.start);
			f64 speed = 0.0;
			if (program->stretched) {
				program->stretch = GetStretch(audio, sampleRate, sample->rate);
				speed = program->stretch.readStep;
			} else {
				constexpr u32 kPlaces = 16;
				for (u32 i = 0; i <= kPlaces; ++i)
					speed = std::max(speed, program->map.GetSpeed((f64)place.start + (f64)(place.end - place.start) * i / kPlaces));
			}
			program->kernel = dsp::SincKernel::Get(speed);
			return program;
		}

		std::shared_ptr<const ClipProgram> Make(const Clip& clip, const Sequence* sequence, const Ref<Sample>& sample, const std::shared_ptr<const TempoMap>& tempo, f64 sampleRate) {
			auto program = std::make_shared<ClipProgram>();
			const f64 end = clips::GetEnd(clip, *tempo);
			program->id = clip.id;
			program->start = tempo->GetFrame(clip.start, sampleRate);
			program->end = tempo->GetFrame(end, sampleRate);
			if (const MIDIClip* midi = clip.GetMIDI(); midi && sequence) {
				const f64 origin = clip.start - midi->offset;
				for (const Note& note : sequence->notes) {
					const f64 from = origin + note.start;
					if (from < clip.start - curves::kBeatEpsilon || from >= end - curves::kBeatEpsilon)
						continue;
					const i64 on = std::max(tempo->GetFrame(from, sampleRate), program->start);
					const i64 off = std::max(tempo->GetFrame(std::min(origin + note.GetEnd(), end), sampleRate), on + 1);
					program->notes.push_back({on, off, note.id, note.pitch, note.velocity});
				}
			}
			if (clip.GetAudio() && sample)
				program->audio = MakeAudio(clip, *program, sample, tempo, sampleRate);
			return program;
		}
	}
}
