#pragma once

#include "Base/Status.h"
#include "Devices/Processor.h"
#include "Host/EditorWindow.h"
#include "Host/HeldNotes.h"
#include "Host/ValueBoard.h"
#include "Model/Device.h"

#include <array>
#include <atomic>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace daw {
	struct PluginParam {
		ParamKey key = 0;
		std::string name;
		std::string group;
		std::string unit;
		std::string legacyName;
		f64 initial = 0.0;
		u32 steps = 0;
		bool automatable = true;
		bool hidden = false;
		bool preset = false;

		bool IsKnob() const { return automatable && !hidden && !preset; }
		bool operator==(const PluginParam&) const = default;
	};

	struct PluginEvent {
		enum class Kind : u8 {
			Loaded,
			Begin,
			Edit,
			End,
			Values,
			Params,
			Latency,
			Touched,
			WantsEditor
		};
		Kind kind = Kind::Touched;
		// an index can change before the event is handled
		ParamKey key = 0;
		f64 value = 0.0;
	};

	class PluginInstance : public Processor {
	public:
		~PluginInstance() override = default;
		PluginInstance(const PluginInstance&) = delete;
		PluginInstance& operator=(const PluginInstance&) = delete;

		const PluginRef& GetRef() const { return mRef; }
		const std::vector<PluginParam>& GetParams() const { return mParams; }
		bool HasNoteInput() const { return mHasNoteInput; }
		bool HasNoteOutput() const { return mHasNoteOutput; }
		bool HasAudioOutput() const { return mHasAudioOutput; }
		bool HasSidechain() const { return mHasSidechain; }
		bool HasEditor() const { return mHasEditor; }

		virtual f64 GetValue(u32 index) const = 0;
		// its value right after it was told one (some plugins round it)
		f64 GetAnswer(u32 index) const { return mTold[index].answer.load(std::memory_order_relaxed); }
		void ReadAnswer(u32 index, f64 told);
		virtual std::string GetText(u32 index) const = 0;
		virtual std::optional<std::string> Format(u32 index, f64 value) const = 0;
		virtual std::string Probe(u32 index, f64 value) { return Format(index, value).value_or(std::string()); }
		virtual std::optional<f64> Parse(u32 index, const std::string& text) = 0;
		virtual void Show(u32 index, f64 value) = 0;
		virtual bool AppliesEdits() const = 0;

		virtual PluginState SaveState() = 0;
		Status LoadState(const PluginState& state);

		void SetUp(f64 sampleRate, bool offline);
		void Prepare(f64 sampleRate) final { SetUp(sampleRate, mOffline); }
		void Clean();
		virtual void UseSidechain(bool) {}
		u32 GetBlockCount() const { return mBlocks.load(std::memory_order_relaxed); }

		u32 GetParamCount() const final { return (u32)mOwnTable->keys.size(); }
		u32 FindParam(ParamKey key) const final;
		u32 GetParamRevision() const final { return mRevision; }
		u32 GetLatency(const Device&) const final { return mLatency; }
		void Process(ProcessContext& context) final;
		void Reset() final;

		void Update();
		std::vector<PluginEvent> TakeEvents() { return std::exchange(mEvents, {}); }

		Status OpenEditor(EditorOptions options);
		void CloseEditor();
		bool IsEditorOpen() const { return mWindow != nullptr; }
		EditorWindow* GetWindow() const { return mWindow.get(); }
		virtual void IdleEditor() = 0;
	protected:
		explicit PluginInstance(PluginRef ref) : mRef(std::move(ref)) {}

		class Claim {
		public:
			explicit Claim(PluginInstance& instance);
			~Claim() { mInstance.mClaims.fetch_sub(1, std::memory_order_release); }
			Claim(const Claim&) = delete;
			Claim& operator=(const Claim&) = delete;
		private:
			PluginInstance& mInstance;
		};

		ParamKey GetKey(u32 index) const { return mOwnTable->keys[index]; }
		bool IsAt(u32 index, f64 value) const;
		bool SetParams(std::vector<PluginParam> params);
		// under a claim
		virtual void OnNewKeys(const std::vector<PluginParam>& before) { (void)before; }

		void ReportEdit(ParamKey key, f64 value);
		void Report(PluginEvent::Kind kind, ParamKey key = 0, f64 value = 0.0) { mEvents.push_back({kind, key, value}); }

		virtual Status ApplyState(const PluginState& state) = 0;
		virtual void Restart() = 0;
		void RestartRunning();

		virtual void OnUpdate() = 0;

		virtual Status AttachEditor(const EditorOptions& options) = 0;
		virtual void DetachEditor() = 0;
		virtual EditorClient& GetEditorClient() = 0;

		virtual void Run(ProcessContext& context) = 0;

		PluginRef mRef;
		bool mHasNoteInput = false;
		bool mHasNoteOutput = false;
		bool mHasAudioOutput = false;
		bool mHasSidechain = false;
		bool mHasEditor = false;
		u32 mLatency = 0;
		f64 mSampleRate = 48000.0;
		bool mOffline = false;
		std::unique_ptr<EditorWindow> mWindow;

		HeldNotes mHeld;
		bool mRelease = false;
		bool mCut = false;
	private:
		struct Told {
			std::atomic<f64> value{std::numeric_limits<f64>::quiet_NaN()};
			std::atomic<f64> answer{std::numeric_limits<f64>::quiet_NaN()};
		};

		// for other threads, replaced as a whole (plugins can report edits anytime)
		struct Table {
			explicit Table(const std::vector<PluginParam>& params);
			u32 Find(ParamKey key) const;

			std::vector<ParamKey> keys;
			std::vector<std::pair<ParamKey, u32>> indexes;
			ValueBoard reported;
		};

		bool Enter(bool waits);

		// main thread only
		std::vector<PluginParam> mParams;
		std::unique_ptr<Table> mOwnTable = std::make_unique<Table>(mParams);
		std::atomic<Table*> mTable{mOwnTable.get()};
		std::atomic<u32> mReporting{0};
		std::vector<Told> mTold;
		u32 mRevision = 0;
		std::vector<PluginEvent> mEvents;
		bool mReady = false;
		bool mStale = false;
		std::optional<std::array<i32, 2>> mEditorPosition;

		std::atomic<u32> mClaims{0};
		std::atomic<bool> mInside{false};
		std::atomic<bool> mForgot{false};
		std::atomic<u32> mBlocks{0};
		u32 mFreshBlocks = 0;
	};

	std::shared_ptr<PluginInstance> OpenPlugin(const PluginRef& ref, const PluginState* state, f64 sampleRate, bool offline, Status& status);

	bool IsPluginThread();
}
