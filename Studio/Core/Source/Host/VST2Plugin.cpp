#include "Host/VST2Plugin.h"

#include "Base/Text.h"
#include "Host/PluginLibrary.h"
#include "Host/VST2Types.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <string_view>
#include <thread>

namespace daw {
	namespace {
		constexpr u32 kShortestPart = 64;
		constexpr u32 kEventCapacity = MIDIList::kCapacity + HeldNotes::kCapacity + 32;

		// protocol allows 8-64 chars, some plugins write hundreds
		constexpr usize kTextSize = 1024;

		// per update, some plugins announce new names constantly
		constexpr usize kNames = 128;

		std::string ReadText(const char* text) {
			return CleanText(Trim(std::string_view(text, strnlen(text, kTextSize))));
		}

		class VST2Plugin final : public PluginInstance, private EditorClient {
		public:
			VST2Plugin(const PluginRef& ref, f64 sampleRate);
			~VST2Plugin() override;

			Status Open();
			std::vector<PluginInfo> Describe();

			f64 GetValue(u32 index) const override { return std::clamp((f64)mEffect->getParameter(mEffect, (i32)index), 0.0, 1.0); }
			std::string GetText(u32 index) const override;
			std::optional<std::string> Format(u32 index, f64 value) const override;
			std::string Probe(u32 index, f64 value) override;
			std::optional<f64> Parse(u32 index, const std::string& text) override;
			void Show(u32, f64) override {}
			bool AppliesEdits() const override { return true; }
			void SetValue(ParamKey key, f64 value) override;

			PluginState SaveState() override;

			void IdleEditor() override;
		protected:
			Status ApplyState(const PluginState& state) override;
			void Restart() override;
			void OnUpdate() override;
			Status AttachEditor(const EditorOptions& options) override;
			void DetachEditor() override { Call(vst2::EffectOpcode::EditorClose); }
			EditorClient& GetEditorClient() override { return *this; }
			void Run(ProcessContext& context) override;
		private:
			static std::intptr_t Answer(vst2::Effect* effect, vst2::HostOpcode opcode, i32 index, std::intptr_t value, void* ptr, f32 opt);
			std::intptr_t HandleRequest(vst2::HostOpcode opcode, i32 index, std::intptr_t value, void* ptr, f32 opt);
			static std::intptr_t CanHostDo(std::string_view capability);

			std::intptr_t Call(vst2::EffectOpcode opcode, i32 index = 0, std::intptr_t value = 0, void* ptr = nullptr, f32 opt = 0.0f) const { return mEffect->dispatcher(mEffect, opcode, index, value, ptr, opt); }
			void Set(u32 index, f32 value) const;
			std::string CallText(vst2::EffectOpcode opcode, i32 index = 0) const;
			PluginParam ReadParam(u32 index) const;
			void ReadParams();
			void ReadNames();
			void Suspend();
			void Resume();
			void SizeBuffers();

			void Release();
			void AddEvent(const MIDIEvent& event, u32 frame);
			void Render(ProcessContext& context, u32 from, u32 to);
			void ReceiveEvents(const vst2::Events& events);

			std::array<i32, 2> GetEditorSize() const;
			void OnEditorClosed() override { CloseEditor(); }
			void OnEditorResized(i32, i32) override {}
			std::array<i32, 2> FitEditorSize(i32, i32) override { return mWindow->GetSize(); }
			void OnEditorScaled(f32) override {}

			vst2::Effect* mEffect = nullptr;
			std::string mFolder;
			std::intptr_t mShellID = 0;
			bool mRunning = false;
			std::atomic<bool> mWantsRestart{false};
			std::atomic<bool> mWantsReload{false};
			bool mRenamed = false;
			std::vector<PluginParam> mNames;

			vst2::TimeInfo mTime = {};
			// separate in/out buffers, some plugins read back their output
			std::vector<f32> mAudio;
			std::vector<f32*> mInputs;
			std::vector<f32*> mOutputs;
			std::array<vst2::MIDIEvent, kEventCapacity> mEvents;
			u32 mEventCount = 0;
			std::vector<u8> mEventList;
			MIDIList* mMade = nullptr;
			u32 mMadeAt = 0;
			std::thread::id mThread;
			bool mWasPlaying = false;
		};

		thread_local VST2Plugin* tOpening = nullptr;
		thread_local const VST2Plugin* tSetting = nullptr;

		class OpeningScope {
		public:
			explicit OpeningScope(VST2Plugin* plugin) { tOpening = plugin; }
			~OpeningScope() { tOpening = nullptr; }
		};

		// values set by the host aren't edits
		class SettingScope {
		public:
			explicit SettingScope(const VST2Plugin* plugin) : mBefore(std::exchange(tSetting, plugin)) {}
			~SettingScope() { tSetting = mBefore; }
			SettingScope(const SettingScope&) = delete;
			SettingScope& operator=(const SettingScope&) = delete;
		private:
			const VST2Plugin* mBefore;
		};
	}

	std::shared_ptr<PluginInstance> OpenVST2(const PluginRef& ref, f64 sampleRate, Status& status) {
		auto plugin = std::make_shared<VST2Plugin>(ref, sampleRate);
		status = plugin->Open();
		return status ? plugin : nullptr;
	}

	Status DescribeVST2(const std::filesystem::path& path, std::vector<PluginInfo>& out) {
		PluginRef ref;
		ref.format = PluginFormat::VST2;
		ref.path = PathText(path);
		VST2Plugin plugin(ref, 48000.0);
		const Status status = plugin.Open();
		if (status)
			out = plugin.Describe();
		return status;
	}

	VST2Plugin::VST2Plugin(const PluginRef& ref, f64 sampleRate) : PluginInstance(ref) {
		mSampleRate = sampleRate;
		mTime.sampleRate = sampleRate;
		mTime.tempo = 120.0;
		mTime.timeSignatureNumerator = 4;
		mTime.timeSignatureDenominator = 4;
	}

	Status VST2Plugin::Open() {
		const std::filesystem::path path = TextPath(mRef.path);
		mFolder = PathText(path.parent_path());
		std::from_chars(mRef.classID.data(), mRef.classID.data() + mRef.classID.size(), mShellID, 16);
		Status status;
		void* library = OpenLibrary(path, status);
		if (!library)
			return status;
		auto main = (vst2::PluginMain)FindFunction(library, "VSTPluginMain");
		if (!main)
			main = (vst2::PluginMain)FindFunction(library, "main");
		if (!main)
			return Status::Error("not a VST2 plugin");

		const OpeningScope scope(this);
		vst2::Effect* effect = main(&VST2Plugin::Answer);
		if (!effect || effect->magic != vst2::kEffectMagic)
			return Status::Error("the plugin couldn't start");
		mEffect = effect;
		mEffect->reserved2 = (std::intptr_t)this;
		Call(vst2::EffectOpcode::Open);

		const std::string name = CallText(vst2::EffectOpcode::GetEffectName);
		mRef.name = !name.empty() ? name : PathText(path.stem());
		mRef.instrument = (mEffect->flags & vst2::kEffectIsSynth) != 0 || Call(vst2::EffectOpcode::GetCategory) == vst2::kCategorySynth;
		mHasEditor = (mEffect->flags & vst2::kEffectHasEditor) != 0;
		const auto canDo = [&](const char* capability) { return Call(vst2::EffectOpcode::CanDo, 0, 0, (void*)capability) > 0; };
		mHasNoteInput = mRef.instrument || canDo("receiveVstMidiEvent") || canDo("receiveVstEvents");
		mHasNoteOutput = canDo("sendVstMidiEvent") || canDo("sendVstEvents");
		mEventList.resize(offsetof(vst2::Events, events) + kEventCapacity * sizeof(vst2::Event*));
		SizeBuffers();
		ReadParams();
		return {};
	}

	VST2Plugin::~VST2Plugin() {
		CloseEditor();
		if (!mEffect)
			return;
		Suspend();
		Call(vst2::EffectOpcode::Close);
	}

	std::vector<PluginInfo> VST2Plugin::Describe() {
		PluginInfo info;
		info.ref = mRef;
		info.vendor = CallText(vst2::EffectOpcode::GetVendorName);
		if (const std::intptr_t version = Call(vst2::EffectOpcode::GetVendorVersion))
			info.version = std::to_string(version);
		if (Call(vst2::EffectOpcode::GetCategory) != vst2::kCategoryShell)
			return {info};
		std::vector<PluginInfo> infos;
		for (;;) {
			char name[kTextSize] = {};
			const std::intptr_t id = Call(vst2::EffectOpcode::GetNextShellPlugin, 0, 0, name);
			if (id == 0 || infos.size() > 1000)
				return infos;
			info.ref.name = ReadText(name);
			info.ref.classID = std::format("{:X}", (u32)id);
			infos.push_back(info);
		}
	}

	std::string VST2Plugin::CallText(vst2::EffectOpcode opcode, i32 index) const {
		char text[kTextSize] = {};
		Call(opcode, index, 0, text);
		return ReadText(text);
	}

	PluginParam VST2Plugin::ReadParam(u32 index) const {
		PluginParam param;
		param.key = index;
		char name[kTextSize] = {};
		Call(vst2::EffectOpcode::GetParameterName, (i32)index, 0, name);
		param.legacyName = name[0] != '\0' ? std::string(name) : std::format("Param {}", index);
		param.name = ReadText(name);
		if (param.name.empty())
			param.name = std::format("Param {}", index);
		param.unit = CallText(vst2::EffectOpcode::GetParameterLabel, (i32)index);
		param.initial = index < GetParamCount() ? GetParams()[index].initial : GetValue(index);
		return param;
	}

	void VST2Plugin::ReadParams() {
		std::vector<PluginParam> params;
		for (i32 i = 0; i < mEffect->numParameters; ++i)
			params.push_back(ReadParam((u32)i));
		SetParams(std::move(params));
	}

	void VST2Plugin::ReadNames() {
		if (mNames.empty() && !std::exchange(mRenamed, false))
			return;
		const usize count = (usize)std::max(mEffect->numParameters, 0);
		for (usize i = 0; i < kNames && mNames.size() < count; ++i)
			mNames.push_back(ReadParam((u32)mNames.size()));
		if (mNames.size() < count)
			return;
		mNames.resize(count);
		if (SetParams(std::exchange(mNames, {})))
			Report(PluginEvent::Kind::Params);
	}

	std::string VST2Plugin::GetText(u32 index) const {
		const std::string text = CallText(vst2::EffectOpcode::GetParameterDisplay, (i32)index);
		const std::string& unit = GetParams()[index].unit;
		return unit.empty() || text.empty() ? text : text + " " + unit;
	}

	std::optional<std::string> VST2Plugin::Format(u32 index, f64 value) const {
		return std::abs(GetValue(index) - value) < 1e-6 ? std::optional(GetText(index)) : std::nullopt;
	}

	void VST2Plugin::Set(u32 index, f32 value) const {
		const SettingScope scope(this);
		mEffect->setParameter(mEffect, (i32)index, value);
	}

	std::string VST2Plugin::Probe(u32 index, f64 value) {
		const f32 before = mEffect->getParameter(mEffect, (i32)index);
		Set(index, (f32)value);
		std::string text = GetText(index);
		Set(index, before);
		return text;
	}

	std::optional<f64> VST2Plugin::Parse(u32 index, const std::string& text) {
		std::string copy = text;
		copy.resize(std::max<usize>(copy.size() + 1, 64));
		const SettingScope scope(this);
		const f32 before = mEffect->getParameter(mEffect, (i32)index);
		if (Call(vst2::EffectOpcode::ParseParameter, (i32)index, 0, copy.data()) != 1)
			return std::nullopt;
		// the call also sets it
		const f64 value = GetValue(index);
		Set(index, before);
		return value;
	}

	void VST2Plugin::SetValue(ParamKey key, f64 value) {
		if (key < GetParamCount())
			Set(key, (f32)value);
	}

	PluginState VST2Plugin::SaveState() {
		PluginState state;
		if ((mEffect->flags & vst2::kEffectProgramChunks) == 0) {
			state.data.resize(GetParamCount() * sizeof(f32));
			for (u32 i = 0; i < GetParamCount(); ++i) {
				const f32 value = mEffect->getParameter(mEffect, (i32)i);
				std::memcpy(state.data.data() + i * sizeof(f32), &value, sizeof(f32));
			}
			return state;
		}
		for (const bool program : {false, true}) {
			void* data = nullptr;
			const std::intptr_t size = Call(vst2::EffectOpcode::GetChunk, program ? 1 : 0, 0, &data);
			if (size <= 0 || !data)
				continue;
			state.data.assign((const u8*)data, (const u8*)data + size);
			state.program = program;
			return state;
		}
		return state;
	}

	Status VST2Plugin::ApplyState(const PluginState& state) {
		if (state.data.empty())
			return {};
		if ((mEffect->flags & vst2::kEffectProgramChunks) != 0) {
			std::vector<u8> copy = state.data;
			Call(vst2::EffectOpcode::SetChunk, state.program ? 1 : 0, (std::intptr_t)copy.size(), copy.data());
		} else {
			for (u32 i = 0; i < GetParamCount() && (i + 1) * sizeof(f32) <= state.data.size(); ++i) {
				f32 value = 0.0f;
				std::memcpy(&value, state.data.data() + i * sizeof(f32), sizeof(f32));
				Set(i, value);
			}
		}
		ReadParams();
		return {};
	}

	void VST2Plugin::SizeBuffers() {
		const usize inputs = (usize)std::max(mEffect->numInputs, 0);
		const usize outputs = (usize)std::max(mEffect->numOutputs, 0);
		mAudio.assign((inputs + outputs) * kBlockFrames, 0.0f);
		mInputs.resize(inputs);
		mOutputs.resize(outputs);
		for (usize i = 0; i < inputs; ++i)
			mInputs[i] = mAudio.data() + i * kBlockFrames;
		for (usize i = 0; i < outputs; ++i)
			mOutputs[i] = mAudio.data() + (inputs + i) * kBlockFrames;
		mHasSidechain = inputs > 2;
		mHasAudioOutput = outputs > 0;
	}

	void VST2Plugin::Suspend() {
		if (!mRunning)
			return;
		mRunning = false;
		Call(vst2::EffectOpcode::StopProcess);
		Call(vst2::EffectOpcode::MainsChanged, 0, 0);
	}

	void VST2Plugin::Resume() {
		mRunning = true;
		Call(vst2::EffectOpcode::MainsChanged, 0, 1);
		Call(vst2::EffectOpcode::StartProcess);
	}

	void VST2Plugin::Restart() {
		Suspend();
		Call(vst2::EffectOpcode::SetSampleRate, 0, 0, nullptr, (f32)mSampleRate);
		Call(vst2::EffectOpcode::SetBlockSize, 0, kBlockFrames);
		SizeBuffers();
		Resume();
		mLatency = (u32)std::max(mEffect->initialDelay, 0);
		// some plugins request a restart here again (endless loop)
		mWantsRestart.store(false, std::memory_order_release);
	}

	void VST2Plugin::OnUpdate() {
		if (mWantsRestart.exchange(false, std::memory_order_acquire))
			RestartRunning();
		if (const u32 latency = (u32)std::max(mEffect->initialDelay, 0); latency != mLatency) {
			mLatency = latency;
			Report(PluginEvent::Kind::Latency);
		}
		if (mWantsReload.exchange(false, std::memory_order_acquire)) {
			Report(PluginEvent::Kind::Values);
			mRenamed = true;
		}
		ReadNames();
	}

	void VST2Plugin::AddEvent(const MIDIEvent& event, u32 frame) {
		if (mEventCount == mEvents.size())
			return;
		vst2::MIDIEvent& out = mEvents[mEventCount];
		out = {};
		out.type = vst2::kEventMIDI;
		out.byteSize = sizeof(vst2::MIDIEvent);
		out.deltaFrames = (i32)frame;
		out.message[0] = event.status;
		out.message[1] = event.data1;
		out.message[2] = event.data2;
		((vst2::Events*)mEventList.data())->events[mEventCount] = (vst2::Event*)&out;
		++mEventCount;
	}

	// same batch as the notes, some plugins only read the last batch
	void VST2Plugin::Release() {
		mHeld.Release([&](const MIDIEvent& end) { AddEvent(end, 0); });
		for (u8 channel = 0; channel < 16; ++channel) {
			AddEvent({0, (u8)(0xB0 | channel), 123, 0, -1}, 0);
			if (mCut)
				AddEvent({0, (u8)(0xB0 | channel), 120, 0, -1}, 0);
		}
		mRelease = false;
		mCut = false;
	}

	void VST2Plugin::Run(ProcessContext& context) {
		mThread = std::this_thread::get_id();
		mMade = context.made;
		const PlayState& play = context.play;
		mTime = {};
		mTime.sampleRate = play.sampleRate;
		mTime.tempo = play.bpm;
		mTime.cycleStartPosition = play.loopStart;
		mTime.cycleEndPosition = play.loopEnd;
		mTime.timeSignatureNumerator = (i32)play.signature.numerator;
		mTime.timeSignatureDenominator = (i32)play.signature.denominator;
		mTime.flags = vst2::kTempoValid | vst2::kTimeSignatureValid | vst2::kPPQPositionValid | vst2::kBarsValid | vst2::kCyclePositionValid;
		if (play.playing)
			mTime.flags |= vst2::kTransportPlaying;
		if (play.looping)
			mTime.flags |= vst2::kTransportCycleActive;
		if (play.jumped || play.playing != mWasPlaying)
			mTime.flags |= vst2::kTransportChanged;
		mWasPlaying = play.playing;

		usize note = 0;
		usize param = 0;
		for (u32 at = 0; at < context.frames;) {
			for (; param < context.params.size() && context.params[param].frame <= at; ++param)
				SetValue(context.params[param].key, context.params[param].value);
			u32 end = context.frames;
			if (param < context.params.size())
				end = std::min(end, std::max(context.params[param].frame, at + kShortestPart));
			mEventCount = 0;
			if (mRelease)
				Release();
			for (; note < context.notes.size() && context.notes[note].frame < end; ++note) {
				mHeld.Follow(context.notes[note]);
				AddEvent(context.notes[note], context.notes[note].frame - at);
			}
			Render(context, at, end);
			mTime.flags &= ~vst2::kTransportChanged;
			at = end;
		}
		mMade = nullptr;
	}

	void VST2Plugin::Render(ProcessContext& context, u32 from, u32 to) {
		const PlayState& play = context.play;
		const u32 frames = to - from;
		mMadeAt = from;
		mTime.samplePosition = (f64)(play.frame + (play.playing ? from : 0));
		mTime.ppqPosition = play.beat + (play.playing ? from * play.GetBeatsPerFrame() : 0.0);
		const f64 bar = play.signature.GetBeatsPerBar();
		mTime.barStartPosition = std::floor(mTime.ppqPosition / bar) * bar;

		if (mEventCount > 0) {
			auto& events = *(vst2::Events*)mEventList.data();
			events.numEvents = (i32)mEventCount;
			events.reserved = 0;
			Call(vst2::EffectOpcode::ProcessEvents, 0, 0, &events);
		}

		f32* left = context.left + from;
		f32* right = context.right + from;
		for (usize i = 0; i < mInputs.size(); ++i) {
			if (mInputs.size() == 1) {
				for (u32 frame = 0; frame < frames; ++frame)
					mInputs[0][frame] = (left[frame] + right[frame]) * 0.5f;
			} else if (i < 2) {
				std::copy_n(i == 0 ? left : right, frames, mInputs[i]);
			} else if (i < 4 && context.detector) {
				std::copy_n(context.detector + from, frames, mInputs[i]);
			} else {
				std::fill_n(mInputs[i], frames, 0.0f);
			}
		}
		for (f32* output : mOutputs)
			std::fill_n(output, frames, 0.0f);
		mEffect->processReplacing(mEffect, mInputs.data(), mOutputs.data(), (i32)frames);
		if (mOutputs.empty())
			return;
		std::copy_n(mOutputs[0], frames, left);
		std::copy_n(mOutputs[mOutputs.size() > 1 ? 1 : 0], frames, right);
	}

	void VST2Plugin::ReceiveEvents(const vst2::Events& events) {
		if (!mMade || std::this_thread::get_id() != mThread)
			return;
		for (i32 i = 0; i < events.numEvents; ++i) {
			const vst2::Event* event = events.events[i];
			if (!event || event->type != vst2::kEventMIDI)
				continue;
			const auto& midi = *(const vst2::MIDIEvent*)event;
			MIDIEvent made;
			made.frame = std::min(mMadeAt + (u32)std::max(midi.deltaFrames, 0), kBlockFrames - 1);
			made.status = midi.message[0];
			made.data1 = midi.message[1] & 127;
			made.data2 = midi.message[2] & 127;
			if (made.status >= 0x80 && made.status < 0xF0)
				mMade->Add(made);
		}
	}

	std::intptr_t VST2Plugin::Answer(vst2::Effect* effect, vst2::HostOpcode opcode, i32 index, std::intptr_t value, void* ptr, f32 opt) {
		if (opcode == vst2::HostOpcode::Version)
			return 2400;
		VST2Plugin* plugin = tOpening;
		if (!plugin && effect)
			plugin = (VST2Plugin*)effect->reserved2;
		return plugin ? plugin->HandleRequest(opcode, index, value, ptr, opt) : 0;
	}

	std::intptr_t VST2Plugin::CanHostDo(std::string_view capability) {
		constexpr std::string_view kKnown[] = {"sendVstEvents", "sendVstMidiEvent", "sendVstTimeInfo", "receiveVstEvents", "receiveVstMidiEvent", "supplyIdle", "sizeWindow", "startStopProcess", "shellCategory", "acceptIOChanges"};
		return std::find(std::begin(kKnown), std::end(kKnown), capability) != std::end(kKnown) ? 1 : 0;
	}

	std::intptr_t VST2Plugin::HandleRequest(vst2::HostOpcode opcode, i32 index, std::intptr_t value, void* ptr, f32 opt) {
		const auto write = [&](const char* text) -> std::intptr_t {
			if (!ptr)
				return 0;
			std::memcpy(ptr, text, std::strlen(text) + 1);
			return 1;
		};
		switch (opcode) {
		case vst2::HostOpcode::Automate:
			if (!tOpening && tSetting != this)
				ReportEdit((ParamKey)index, opt);
			return 0;
		case vst2::HostOpcode::BeginEdit:
		case vst2::HostOpcode::EndEdit:
			if (IsPluginThread() && index >= 0 && (u32)index < GetParamCount())
				Report(opcode == vst2::HostOpcode::BeginEdit ? PluginEvent::Kind::Begin : PluginEvent::Kind::End, (ParamKey)index, GetValue((u32)index));
			return 1;
		case vst2::HostOpcode::CurrentID:
			return mShellID;
		case vst2::HostOpcode::WantsMIDI:
			return 1;
		case vst2::HostOpcode::GetTime:
			return (std::intptr_t)&mTime;
		case vst2::HostOpcode::ProcessEvents:
			if (ptr)
				ReceiveEvents(*(const vst2::Events*)ptr);
			return 1;
		case vst2::HostOpcode::IOChanged:
			mWantsRestart.store(!tOpening, std::memory_order_release);
			return 1;
		case vst2::HostOpcode::UpdateDisplay:
			mWantsReload.store(!tOpening, std::memory_order_release);
			return 1;
		case vst2::HostOpcode::SizeWindow:
			if (!mWindow || !IsPluginThread())
				return 0;
			mWindow->Resize(index, (i32)value);
			return 1;
		case vst2::HostOpcode::GetSampleRate:
			return (std::intptr_t)mSampleRate;
		case vst2::HostOpcode::GetBlockSize:
			return kBlockFrames;
		case vst2::HostOpcode::GetCurrentProcessLevel:
			if (mOffline)
				return vst2::kProcessLevelOffline;
			return IsPluginThread() ? vst2::kProcessLevelUser : vst2::kProcessLevelRealtime;
		case vst2::HostOpcode::GetVendorName:
			return write("MSDAW");
		case vst2::HostOpcode::GetProductName:
			return write("MSDAW Host");
		case vst2::HostOpcode::GetVendorVersion:
			return 1000;
		case vst2::HostOpcode::CanDo:
			return ptr ? CanHostDo((const char*)ptr) : 0;
		case vst2::HostOpcode::GetLanguage:
			return 1;
		case vst2::HostOpcode::GetDirectory:
			return (std::intptr_t)mFolder.c_str();
		default:
			return 0;
		}
	}

	std::array<i32, 2> VST2Plugin::GetEditorSize() const {
		vst2::Rect* rect = nullptr;
		Call(vst2::EffectOpcode::EditorGetRect, 0, 0, &rect);
		if (!rect || rect->right <= rect->left || rect->bottom <= rect->top)
			return {400, 300};
		return {rect->right - rect->left, rect->bottom - rect->top};
	}

	Status VST2Plugin::AttachEditor(const EditorOptions&) {
		// some plugins only report a size after opening
		std::array<i32, 2> size = GetEditorSize();
		mWindow->Resize(size[0], size[1]);
		Call(vst2::EffectOpcode::EditorOpen, 0, 0, mWindow->GetHandle());
		size = GetEditorSize();
		mWindow->Resize(size[0], size[1]);
		return {};
	}

	void VST2Plugin::IdleEditor() {
		if (!mWindow)
			return;
		const EditorWindow::Scope scope(*mWindow);
		Call(vst2::EffectOpcode::EditorIdle);
	}
}
