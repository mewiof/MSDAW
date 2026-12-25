#include "Host/PluginInstance.h"

#include "Host/VST2Plugin.h"
#include "Host/VST3Plugin.h"

#include <immintrin.h>

#include <algorithm>
#include <cmath>
#include <thread>

namespace daw {
	static std::atomic<std::thread::id> sThread;

	bool IsPluginThread() {
		return sThread.load(std::memory_order_relaxed) == std::this_thread::get_id();
	}

	std::shared_ptr<PluginInstance> OpenPlugin(const PluginRef& ref, const PluginState* state, f64 sampleRate, bool offline, Status& status) {
		sThread.store(std::this_thread::get_id(), std::memory_order_relaxed);
		std::shared_ptr<PluginInstance> plugin = ref.format == PluginFormat::VST2 ? OpenVST2(ref, sampleRate, status) : OpenVST3(ref, status);
		if (!plugin)
			return nullptr;
		if (state)
			status = plugin->LoadState(*state);
		plugin->SetUp(sampleRate, offline);
		plugin->TakeEvents();
		return plugin;
	}

	// seq_cst on both flags (weaker orders let both sides in)
	PluginInstance::Claim::Claim(PluginInstance& instance) : mInstance(instance) {
		mInstance.mClaims.fetch_add(1, std::memory_order_seq_cst);
		while (mInstance.mInside.load(std::memory_order_seq_cst))
			std::this_thread::yield();
	}

	bool PluginInstance::Enter(bool waits) {
		for (;; std::this_thread::yield()) {
			mInside.store(true, std::memory_order_seq_cst);
			const bool claimed = mClaims.load(std::memory_order_seq_cst) > 0;
			if (!claimed && mReady)
				return true;
			mInside.store(false, std::memory_order_release);
			if (!claimed || !waits)
				return false;
		}
	}

	void PluginInstance::Process(ProcessContext& context) {
		// a skipped block is a hole in the exported file
		if (!Enter(context.play.offline)) {
			std::fill_n(context.left, context.frames, 0.0f);
			std::fill_n(context.right, context.frames, 0.0f);
			mRelease = true;
			context.forgot = true;
			return;
		}
		if (mForgot.exchange(false, std::memory_order_acquire))
			context.forgot = true;
		const u32 control = _mm_getcsr();
		Run(context);
		_mm_setcsr(control);
		mBlocks.fetch_add(1, std::memory_order_relaxed);
		mInside.store(false, std::memory_order_release);
	}

	void PluginInstance::Reset() {
		mRelease = true;
		mCut = true;
	}

	PluginInstance::Table::Table(const std::vector<PluginParam>& params) {
		for (u32 i = 0; i < params.size(); ++i) {
			keys.push_back(params[i].key);
			indexes.push_back({params[i].key, i});
		}
		std::sort(indexes.begin(), indexes.end());
		reported.Resize((u32)params.size());
	}

	u32 PluginInstance::Table::Find(ParamKey key) const {
		const auto found = std::ranges::lower_bound(indexes, key, {}, &std::pair<ParamKey, u32>::first);
		return found != indexes.end() && found->first == key ? found->second : (u32)indexes.size();
	}

	void PluginInstance::ReadAnswer(u32 index, f64 told) {
		mTold[index].value.store(told, std::memory_order_relaxed);
		mTold[index].answer.store(GetValue(index), std::memory_order_relaxed);
	}

	bool PluginInstance::IsAt(u32 index, f64 value) const {
		const auto isSame = [](f64 a, f64 b) { return std::abs(a - b) < 1e-6; };
		const f64 now = GetValue(index);
		return isSame(now, value) || (isSame(value, mTold[index].value.load(std::memory_order_relaxed)) && isSame(now, GetAnswer(index)));
	}

	u32 PluginInstance::FindParam(ParamKey key) const {
		return mOwnTable->Find(key);
	}

	bool PluginInstance::SetParams(std::vector<PluginParam> params) {
		if (params == mParams)
			return false;
		mParams.swap(params);
		if (std::ranges::equal(params, mParams, {}, &PluginParam::key, &PluginParam::key))
			return true;
		auto table = std::make_unique<Table>(mParams);
		{
			const Claim claim(*this);
			mOwnTable.swap(table);
			mTable.store(mOwnTable.get(), std::memory_order_seq_cst);
			mTold = std::vector<Told>(mParams.size());
			++mRevision;
			mForgot.store(true, std::memory_order_release);
			OnNewKeys(params);
		}
		while (mReporting.load(std::memory_order_seq_cst) > 0)
			std::this_thread::yield();
		table->reported.Take([&](u32 index, f64 value) { Report(PluginEvent::Kind::Edit, table->keys[index], value); });
		return true;
	}

	Status PluginInstance::LoadState(const PluginState& state) {
		const Claim claim(*this);
		std::vector<PluginEvent> events = std::move(mEvents);
		const Status status = ApplyState(state);
		mEvents = std::move(events);
		mForgot.store(true, std::memory_order_release);
		return status;
	}

	void PluginInstance::SetUp(f64 sampleRate, bool offline) {
		if (mReady && !mStale && sampleRate == mSampleRate && offline == mOffline && mBlocks.load(std::memory_order_relaxed) == mFreshBlocks)
			return;
		const Claim claim(*this);
		mSampleRate = sampleRate;
		mOffline = offline;
		Restart();
		mReady = true;
		mStale = false;
		mFreshBlocks = mBlocks.load(std::memory_order_relaxed);
	}

	void PluginInstance::RestartRunning() {
		// a restart cuts notes + tails (a hole in the exported file)
		mStale = mOffline;
		if (mStale)
			return;
		const Claim claim(*this);
		const u32 before = mLatency;
		Restart();
		if (mLatency != before)
			Report(PluginEvent::Kind::Latency);
	}

	void PluginInstance::Clean() {
		if (mReady && !mOffline)
			SetUp(mSampleRate, mOffline);
	}

	void PluginInstance::ReportEdit(ParamKey key, f64 value) {
		value = std::clamp(value, 0.0, 1.0);
		if (IsPluginThread()) {
			Report(PluginEvent::Kind::Edit, key, value);
			return;
		}
		mReporting.fetch_add(1, std::memory_order_seq_cst);
		Table& table = *mTable.load(std::memory_order_seq_cst);
		table.reported.Set(table.Find(key), value);
		mReporting.fetch_sub(1, std::memory_order_release);
	}

	void PluginInstance::Update() {
		mOwnTable->reported.Take([&](u32 index, f64 value) { Report(PluginEvent::Kind::Edit, GetKey(index), value); });
		OnUpdate();
	}

	Status PluginInstance::OpenEditor(EditorOptions options) {
		if (!mHasEditor)
			return Status::Error("the plugin has no window");
		if (mWindow) {
			mWindow->Focus();
			return {};
		}
		if (!options.position)
			options.position = mEditorPosition;
		mWindow = std::make_unique<EditorWindow>(GetEditorClient(), options.title.empty() ? mRef.name : options.title, options);
		if (!mWindow->GetHandle()) {
			mWindow.reset();
			return Status::Error("couldn't open a window");
		}
		const EditorWindow::Scope scope(*mWindow);
		const Status status = AttachEditor(options);
		if (status)
			mWindow->Show();
		else
			mWindow.reset();
		return status;
	}

	void PluginInstance::CloseEditor() {
		const std::unique_ptr<EditorWindow> window = std::move(mWindow);
		if (!window)
			return;
		if (window->GetHandle())
			mEditorPosition = window->GetPosition();
		const EditorWindow::Scope scope(*window);
		DetachEditor();
	}
}
