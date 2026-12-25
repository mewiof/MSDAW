#pragma once

#include "Base/Types.h"
#include "DSP/FFT.h"
#include "DSP/Sinc.h"

#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace daw::dsp {
	class SourceMap {
	public:
		virtual ~SourceMap() = default;
		virtual f64 GetPosition(f64 frame) const = 0;
		virtual f64 GetFrame(f64 position) const = 0;
	};

	struct StretchSource {
		const f32* left = nullptr;
		const f32* right = nullptr;
		usize frames = 0;
		bool reversed = false;
		const SincKernel* kernel = nullptr;
		std::span<const u32> onsets;

		void Read(f64 position, f64 step, f32* leftOut, f32* rightOut, u32 count) const;
	};

	struct StretchSettings {
		enum class Method : u8 {
			Aligned,
			Scattered,
			Spectral
		};
		Method method = Method::Aligned;
		f64 grainFrames = 3840.0;
		u32 overlap = 4;
		f64 fade = 1.0;
		f64 reach = 480.0;
		f64 drift = 480.0;
		f64 readStep = 1.0;
		f64 pitchRatio = 1.0;
		f64 formants = 0.0;
		f64 sampleRate = 48000.0;
	};

	class Stretcher {
	public:
		Stretcher();

		void Render(const StretchSource& source, const StretchSettings& settings, const SourceMap& map, i64 at, u32 frames, f32* left, f32* right);
		void Restart() { mRunning = false; }
		void SetLead(f64 hops) { mLead = hops; }
	private:
		static constexpr usize kRing = 1 << 15;
		static constexpr usize kLargestTransform = 8192;
		static constexpr usize kLongestGrain = kRing / 2;

		struct Slice {
			bool hasStart = false;
			bool hasEnd = false;
			f64 start = 0.0;
			f64 end = 0.0;
			f64 sourceStart = 0.0;
			f64 sourceEnd = 0.0;
		};

		void Start(const StretchSource& source, const StretchSettings& settings, const SourceMap& map, i64 at);
		void EnterSlice(const StretchSource& source, const SourceMap& map, usize next);
		f64 GetHead() const { return mSlice.sourceStart + (mCenter - mSlice.start) * mSettings.readStep; }
		f64 GetTail() const { return mSlice.sourceEnd - (mSlice.end - mCenter) * mSettings.readStep; }
		std::pair<f64, f64> GetRoom(f64 half) const;
		f64 Place(const StretchSource& source, const SourceMap& map);
		f64 Align(const StretchSource& source, f64 wanted, f64 natural);
		void ReadAround(const StretchSource& source, f64 position, f64 lead, f32* left, f32* right, u32 frames);
		f32 GetShare(i64 frame) const;
		void AddGrain(const StretchSource& source, const SourceMap& map);
		void AddSpectrum(const StretchSource& source, const SourceMap& map);
		void Analyze(const StretchSource& source, f64 center, FFT& fft, f32* const spectrum[4]);
		void ShapeFormants(usize half, f32* const spectrum[4]);
		FFT& GetTransform(usize size);

		bool mRunning = false;
		f64 mLead = 0.0;
		StretchSettings mSettings;
		i64 mNext = 0;
		f64 mCenter = 0.0;
		f64 mHop = 960.0;
		f64 mHalf = 1920.0;
		Slice mSlice;
		usize mNextOnset = 0;
		bool mFirst = true;
		f64 mLastPosition = 0.0;

		std::vector<f32> mSum[2];
		std::vector<f32> mWeight;
		std::vector<f32> mGrainAudio[2];

		std::vector<f32> mLast[4];
		std::vector<f32> mCurrent[4];
		std::vector<f32> mBefore[4];
		std::vector<f32> mTurn[2];
		std::vector<f32> mPower;
		std::vector<f32> mWork[2];
		std::vector<f64> mEnvelope;
		std::vector<std::unique_ptr<FFT>> mTransforms;

		std::vector<f32> mTarget;
		std::vector<f32> mCandidates;
		std::vector<f32> mOther;
	};
}
