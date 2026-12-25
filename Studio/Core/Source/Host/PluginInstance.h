#pragma once

#include "Base/Status.h"
#include "Devices/Processor.h"
#include "Host/EditorWindow.h"
#include "Host/HeldNotes.h"
#include "Host/ValueBoard.h"
#include "Model/Device.h"

#include <array>
#include <atomic>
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
		u32 index = 0;
		f64 value = 0.0;
	};

	class PluginInstance : public Processor {
	public:
		~PluginInstance() override = default;
		PluginInstance(const PluginInstance&) = delete;
		PluginInstance& operator=(const PluginInstance&) = delete;

		const PluginRef& GetRef() const { return mRef; }
		const std::vector<PluginParam>& GetParams() const { return mParams; }
		bool HasNoteOutput() const { return mHasNoteOutput; }
		bool HasAudioOutput() const { return mHasAudioOutput; }
		bool HasSidechain() const { return mHasSidechain; }
		bool HasEditor() const { return mHasEditor; }

		virtual f64 GetValue(u32 index) const = 0;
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
		u32 GetBlockCount() const { return mBlocks.load(std::memory_order_relaxed); }

		u32 GetParamCount() const final { return (u32)mParams.size(); }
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

		void SetParams(std::vector<PluginParam> params);

		void ReportEdit(u32 index, f64 value);
		void Report(PluginEvent::Kind kind, u32 index = 0, f64 value = 0.0) { mEvents.push_back({kind, index, value}); }

		virtual Status ApplyState(const PluginState& state) = 0;
		virtual void Restart() = 0;
		void RestartRunning();

		virtual void OnUpdate() = 0;

		virtual Status AttachEditor(const EditorOptions& options) = 0;
		virtual void DetachEditor() = 0;
		virtual EditorClient& GetEditorClient() = 0;

		virtual void Run(ProcessContext& context) = 0;

		PluginRef mRef;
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
		bool Enter(bool waits);

		std::vector<PluginParam> mParams;
		std::vector<std::pair<ParamKey, u32>> mKeys;
		u32 mRevision = 0;
		std::vector<PluginEvent> mEvents;
		bool mReady = false;
		std::optional<std::array<i32, 2>> mEditorPosition;

		ValueBoard mReported;
		std::atomic<u32> mClaims{0};
		std::atomic<bool> mInside{false};
		std::atomic<bool> mForgot{false};
		std::atomic<u32> mBlocks{0};
		u32 mFreshBlocks = 0;
	};

	std::shared_ptr<PluginInstance> OpenPlugin(const PluginRef& ref, const PluginState* state, f64 sampleRate, bool offline, Status& status);

	bool IsPluginThread();
}
