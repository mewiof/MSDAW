#include "Engine/Exporter.h"

#include "Base/Thread.h"
#include "DSP/Math.h"

#include <algorithm>
#include <array>

namespace daw {
	namespace {
		constexpr f32 kSilence = 0.00006f;
		constexpr f64 kSilentSeconds = 0.5;
		constexpr f32 kSettled = 0.0001f;
		constexpr f32 kSteady = 0.9f;
		constexpr i64 kSettleFrames = 2048;
		constexpr f64 kSettleSeconds = 0.5;

		class StillMeter {
		public:
			void Add(const f32* left, const f32* right, u32 frames) {
				const auto [leftLow, leftHigh] = std::minmax_element(left, left + frames);
				const auto [rightLow, rightHigh] = std::minmax_element(right, right + frames);
				const std::array<Span, 2> block = {Span{*leftLow, *leftHigh}, Span{*rightLow, *rightHigh}};
				std::array<Span, 2> all;
				bool still = true;
				for (usize i = 0; i < 2; ++i) {
					all[i] = {std::min(mSpans[i].low, block[i].low), std::max(mSpans[i].high, block[i].high)};
					still &= all[i].high - all[i].low < kSilence;
				}
				mSpans = still ? all : block;
				mFrames = still ? mFrames + frames : 0;
			}
			i64 GetFrames() const { return mFrames; }
		private:
			struct Span {
				f32 low = 0.0f;
				f32 high = 0.0f;
			};
			std::array<Span, 2> mSpans{};
			i64 mFrames = 0;
		};
	}

	Exporter::Exporter(Renderer& renderer, std::unique_ptr<RenderPlan> plan, Settings settings) : mRenderer(renderer), mPlan(std::move(plan)), mSettings(std::move(settings)) {}

	Exporter::~Exporter() {
		Cancel();
		if (mThread.joinable())
			mThread.join();
	}

	void Exporter::Start() {
		mThread = std::thread([this] {
			LowerThreadPriority();
			Run();
		});
	}

	Status Exporter::Run() {
		mResult = Render();
		mProgress.store(1.0f, std::memory_order_relaxed);
		{
			const std::lock_guard lock(mMutex);
			mDone.store(true, std::memory_order_release);
		}
		mFinished.notify_all();
		return mResult;
	}

	void Exporter::Wait(std::chrono::milliseconds longest) {
		std::unique_lock lock(mMutex);
		mFinished.wait_for(lock, longest, [this] { return IsDone(); });
	}

	void Exporter::Settle(u32 latency, f64 rate) {
		const auto run = [&](i64 frames) {
			f32 left[kBlockFrames];
			f32 right[kBlockFrames];
			f32 peak = 0.0f;
			for (i64 at = 0; at < frames && !mCanceled.load(std::memory_order_relaxed); at += kBlockFrames) {
				mRenderer.Render(left, right);
				for (u32 i = 0; i < kBlockFrames; ++i)
					peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
			}
			return peak;
		};
		run(latency);
		f32 before = run(kSettleFrames);
		for (i64 at = 0; before > kSettled && at < (i64)(kSettleSeconds * rate); at += kSettleFrames) {
			const f32 now = run(kSettleFrames);
			if (now > before * kSteady)
				return;
			before = now;
		}
	}

	Status Exporter::Render() {
		const f64 rate = mPlan->sampleRate;
		const i64 length = mPlan->tempo->GetFrame(mSettings.end, rate) - mPlan->tempo->GetFrame(mSettings.start, rate);
		if (length <= 0)
			return Status::Error("Nothing to export");
		WaveWriter writer;
		if (const Status status = writer.Open(mSettings.path, (u32)std::lround(rate), mSettings.format, mSettings.dither); !status)
			return status;

		const u32 latency = mPlan->latency;
		mRenderer.StartOver(std::move(mPlan));
		RenderCommand command;
		command.kind = RenderCommand::Kind::Seek;
		command.beat = mSettings.start;
		mRenderer.Send(command);
		Settle(latency, rate);
		command.kind = RenderCommand::Kind::Play;
		mRenderer.Send(command);

		const i64 longest = length + (i64)(mSettings.tail * rate);
		StillMeter still;
		dsp::LoudnessMeter meter;
		dsp::LoudnessHistory loudness;
		meter.Prepare(rate);
		f32 left[kBlockFrames];
		f32 right[kBlockFrames];
		for (i64 at = -(i64)latency; at < longest; at += kBlockFrames) {
			if (mCanceled.load(std::memory_order_relaxed))
				return Status::Error("");
			mRenderer.Render(left, right);
			const u32 from = (u32)std::clamp<i64>(-at, 0, kBlockFrames);
			u32 to = (u32)std::min<i64>(longest - at, kBlockFrames);
			if (to <= from)
				continue;
			for (u32 i = from; i < to; ++i) {
				mPeak = std::max({mPeak, std::abs(left[i]), std::abs(right[i])});
				if (meter.Add(left[i], right[i]))
					loudness.Add(meter.GetStep());
			}
			if (const Status status = writer.Write(left + from, right + from, to - from); !status)
				return status;
			still.Add(left + from, right + from, to - from);
			if (at + to >= length && still.GetFrames() > (i64)(kSilentSeconds * rate))
				break;
			mProgress.store(std::clamp((f32)(at + latency) / (f32)(length + latency), 0.0f, 1.0f), std::memory_order_relaxed);
		}
		mLoudness = loudness.GetIntegrated();
		mSeconds = (f64)writer.GetFrames() / rate;
		return writer.Close();
	}
}
