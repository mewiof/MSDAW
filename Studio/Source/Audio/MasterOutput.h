#pragma once

#include "Shalltear.h"

#include "Engine/AudioEngine.h"

namespace daw {
	class MasterOutput {
	public:
		static void Register(const void* owner);

		~MasterOutput() { Stop(); }

		void Start(AudioEngine& engine);
		void Stop();
		void Update(f64 seconds);
		bool IsRunning() const { return mRunning; }
	private:
		bool Play();

		AudioEngine* mEngine = nullptr;
		AudioVoice mVoice;
		Handle<AudioResource> mCarrier;
		bool mRunning = false;
		u64 mBlocks = 0;
		f64 mHeard = 0.0;
		f64 mTried = 0.0;
	};
}
