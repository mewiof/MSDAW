#include "Audio/MasterOutput.h"

#include <atomic>
#include <thread>

namespace daw {
	namespace {
		constexpr const char* kEffectName = "MSDAW Master";
		constexpr f64 kPatience = 0.5;

		std::atomic<AudioEngine*> sEngine{nullptr};
		std::atomic<bool> sInside{false};
		std::atomic<u32> sRate{0};
		std::atomic<u64> sBlocks{0};

		void Clear(AudioBlock& block) {
			for (u32 channel = 0; channel < block.channels; ++channel)
				std::fill_n(block.data + channel * block.stride, block.frames, 0.0f);
		}

		class CarrierInstance final : public IAudioGeneratorInstance {
		public:
			~CarrierInstance() = default;

			u32 Process(AudioBlock& out, u64) [[clang::nonblocking]] override {
				Clear(out);
				return out.frames;
			}
			void Release() override { delete this; }
		};

		class MasterEffect final : public IAudioEffect {
		public:
			explicit MasterEffect(u32 sampleRate) : mSampleRate(sampleRate) {}
			~MasterEffect() = default;

			void Process(AudioBlock& block, const AudioBlock*) [[clang::nonblocking]] override {
				sBlocks.fetch_add(1, std::memory_order_relaxed);
				sInside.store(true);
				Clear(block);
				if (AudioEngine* engine = sEngine.load(); engine && sRate.load() == mSampleRate)
					Render(*engine, block);
				sInside.store(false);
			}
			void Release() override { delete this; }
		private:
			void Render(AudioEngine& engine, AudioBlock& block) {
				if (block.channels > 1) {
					engine.Render(block.data, block.data + block.stride, block.frames);
					return;
				}
				for (u32 done = 0; done < block.frames; done += kMonoFrames) {
					const u32 frames = std::min(block.frames - done, kMonoFrames);
					engine.Render(mLeft, mRight, frames);
					for (u32 i = 0; i < frames; ++i)
						block.data[done + i] = 0.5f * (mLeft[i] + mRight[i]);
				}
			}

			static constexpr u32 kMonoFrames = 256;

			u32 mSampleRate;
			f32 mLeft[kMonoFrames] = {};
			f32 mRight[kMonoFrames] = {};
		};

		class MasterEffectDefinition final : public IAudioEffectDefinition {
		public:
			IAudioEffect* CreateEffect(const AudioEffectContext& context) override { return new MasterEffect(context.sampleRate); }
		};

		MasterEffectDefinition sDefinition;
	}

	class SilentCarrier : public AudioGenerator {
	public:
		SLT_REFLECT_CLASS(SilentCarrier)
		SLT_REFLECT_PARENT(AudioGenerator)
		SLT_REFLECT_CREATABLE()
		SLT_END_REFLECT()

		IAudioGeneratorInstance* CreateInstance(const AudioGeneratorFormat& suggested, AudioGeneratorFormat& chosen) override {
			chosen.sampleRate = suggested.sampleRate;
			chosen.channels = 2;
			return new CarrierInstance();
		}
	};

	void MasterOutput::Register(const void* owner) {
		AudioEffects::Register(kEffectName, &sDefinition, owner);
	}

	void MasterOutput::Start(AudioEngine& engine) {
		Stop();
		mEngine = &engine;
		mCarrier = Handle<AudioResource>(New<SilentCarrier>(MemTag::Audio));
		sRate.store(0);
		sEngine.store(&engine);
		Play();
	}

	void MasterOutput::Stop() {
		if (!mEngine)
			return;
		sEngine.store(nullptr);
		while (sInside.load())
			std::this_thread::yield();
		Audio::Stop(mVoice);
		mVoice = {};
		if (AudioResource* carrier = mCarrier.Get())
			Delete(carrier);
		mCarrier = {};
		mEngine = nullptr;
		mRunning = false;
	}

	bool MasterOutput::Play() {
		AudioVoiceEffect effect;
		effect.effect = kEffectName;
		AudioPlayParams params;
		params.priority = 0;
		params.effects = {&effect, 1};
		mVoice = Audio::Play(mCarrier, params);
		return mVoice.IsValid();
	}

	void MasterOutput::Update(f64 seconds) {
		if (!mEngine)
			return;
		const u32 rate = Audio::GetOutputSampleRate();
		if (rate != 0 && rate != sRate.load()) {
			mEngine->SetSampleRate(rate);
			// guess, output latency isn't reported by the engine
			mEngine->SetOutputLatency(rate / 50 + 256);
			sRate.store(rate);
		}

		const u64 blocks = sBlocks.load(std::memory_order_relaxed);
		if (blocks != mBlocks)
			mHeard = seconds;
		mBlocks = blocks;
		mRunning = seconds - mHeard < kPatience;
		if (mRunning || seconds - mTried < 1.0)
			return;
		mTried = seconds;
		if (!Audio::IsPlaying(mVoice))
			Play();
	}
}

SLT_REGISTER_TYPE(daw::SilentCarrier)
