#include "Engine/Preview.h"

#include "Devices/Processor.h"

#include <algorithm>

namespace daw {
	namespace {
		constexpr f32 kFadeFrames = 256.0f;
	}

	Preview::~Preview() {
		delete mPending.exchange(nullptr);
		delete mVoice;
		delete mFading;
		Voice* voice = nullptr;
		while (mRetired.Pop(voice))
			delete voice;
	}

	void Preview::Submit(std::unique_ptr<Voice> voice) {
		mSample = voice->sample;
		voice->number = ++mNumber;
		delete mPending.exchange(voice.release(), std::memory_order_acq_rel);
	}

	void Preview::Play(Ref<Sample> sample, f64 rate) {
		auto voice = std::make_unique<Voice>();
		voice->step = sample->rate / rate;
		voice->kernel = dsp::SincKernel::Get(voice->step);
		voice->sample = std::move(sample);
		Submit(std::move(voice));
	}

	void Preview::Stop() {
		if (mSample)
			Submit(std::make_unique<Voice>());
	}

	void Preview::Collect() {
		Voice* voice = nullptr;
		while (mRetired.Pop(voice))
			delete voice;
		if (mEnded.load(std::memory_order_relaxed) == mNumber)
			mSample = nullptr;
	}

	void Preview::Mix(Voice& voice, f32 fade, Slope gain, f32* left, f32* right, u32 frames) {
		f32 audio[2][kBlockFrames];
		voice.kernel->Read(voice.sample->GetLeft(), voice.sample->GetRight(), voice.sample->GetFrames(), voice.position, voice.step, audio[0], audio[1], frames);
		voice.position += voice.step * frames;
		for (u32 i = 0; i < frames; ++i) {
			voice.level = std::clamp(voice.level + fade, 0.0f, 1.0f);
			const f32 level = voice.level * (gain.start + gain.step * (f32)i);
			left[i] += audio[0][i] * level;
			right[i] += audio[1][i] * level;
		}
	}

	void Preview::Render(f32* left, f32* right, u32 frames) {
		const f32 level = mLevel.load(std::memory_order_relaxed);
		if (!mFading && (!mVoice || !mVoice->sample))
			mGain = level;
		if (!mFading && mPending.load(std::memory_order_relaxed)) {
			if (Voice* next = mPending.exchange(nullptr, std::memory_order_acquire)) {
				mFading = mVoice;
				mVoice = next;
			}
		}
		for (u32 at = 0; at < frames; at += kBlockFrames) {
			const u32 count = std::min(kBlockFrames, frames - at);
			const f32 most = (f32)count / kFadeFrames;
			const f32 next = std::clamp(level, mGain - most, mGain + most);
			const Slope gain = {mGain, (next - mGain) / (f32)count};
			mGain = next;
			if (mFading) {
				if (mFading->sample && mFading->level > 0.0f)
					Mix(*mFading, -1.0f / kFadeFrames, gain, left + at, right + at, count);
				if ((!mFading->sample || mFading->level <= 0.0f) && mRetired.Push(mFading))
					mFading = nullptr;
			}
			if (!mVoice || !mVoice->sample)
				continue;
			Mix(*mVoice, 0.0f, gain, left + at, right + at, count);
			if (mVoice->position >= (f64)mVoice->sample->GetFrames() && !mRetired.IsFull()) {
				mEnded.store(mVoice->number, std::memory_order_relaxed);
				mRetired.Push(mVoice);
				mVoice = nullptr;
			}
		}
	}
}
