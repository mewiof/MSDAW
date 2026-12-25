#include "Host/VST3Plugin.h"

#include "Base/Text.h"
#include "Host/VST3Support.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "pluginterfaces/vst/vstspeaker.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <map>

namespace daw {
	namespace sdk = Steinberg;
	namespace vst = Steinberg::Vst;

	namespace {
		const sdk::FIDString kWindowType = SMTG_OS_LINUX ? sdk::kPlatformTypeX11EmbedWindowID : sdk::kPlatformTypeHWND;
		constexpr u32 kChannels = 16;
		constexpr u32 kControllers = vst::kCountCtrlNumber;
		constexpr sdk::int32 kRestartFlags = vst::kReloadComponent | vst::kIoChanged | vst::kLatencyChanged;

		class VST3Plugin;

		class ComponentHandler final : public sdk::U::Implements<sdk::U::Directly<vst::IComponentHandler, vst::IComponentHandler2>> {
		public:
			explicit ComponentHandler(VST3Plugin& plugin) : mPlugin(&plugin) {}
			void Detach() { mPlugin = nullptr; }

			sdk::tresult PLUGIN_API beginEdit(vst::ParamID id) override;
			sdk::tresult PLUGIN_API performEdit(vst::ParamID id, vst::ParamValue value) override;
			sdk::tresult PLUGIN_API endEdit(vst::ParamID id) override;
			sdk::tresult PLUGIN_API restartComponent(sdk::int32 flags) override;
			sdk::tresult PLUGIN_API setDirty(sdk::TBool state) override;
			sdk::tresult PLUGIN_API requestOpenEditor(sdk::FIDString name) override;
			sdk::tresult PLUGIN_API startGroupEdit() override { return sdk::kResultOk; }
			sdk::tresult PLUGIN_API finishGroupEdit() override { return sdk::kResultOk; }
		private:
			VST3Plugin* mPlugin;
		};

		using FrameInterfaces = sdk::U::Implements<sdk::U::Directly<sdk::IPlugFrame>>;
		class ViewFrame final : public FrameInterfaces {
		public:
			explicit ViewFrame(VST3Plugin& plugin) : mPlugin(&plugin) {}
			void Detach() { mPlugin = nullptr; }

			sdk::tresult PLUGIN_API queryInterface(const sdk::TUID id, void** object) override { return vst3::FindRunLoop(id, object) ? sdk::kResultOk : FrameInterfaces::queryInterface(id, object); }
			sdk::tresult PLUGIN_API resizeView(sdk::IPlugView* view, sdk::ViewRect* size) override;
		private:
			VST3Plugin* mPlugin;
		};

		class VST3Plugin final : public PluginInstance, private EditorClient {
		public:
			explicit VST3Plugin(const PluginRef& ref) : PluginInstance(ref) {}
			~VST3Plugin() override;

			Status Open();

			f64 GetValue(u32 index) const override { return mController ? std::clamp(mController->getParamNormalized(GetParams()[index].key), 0.0, 1.0) : 0.0; }
			std::string GetText(u32 index) const override { return Format(index, GetValue(index)).value_or(std::string()); }
			std::optional<std::string> Format(u32 index, f64 value) const override;
			std::optional<f64> Parse(u32 index, const std::string& text) override;
			void Show(u32 index, f64 value) override;
			bool AppliesEdits() const override { return false; }
			void SetValue(ParamKey key, f64 value) override;

			PluginState SaveState() override;
			void UseSidechain(bool on) override;

			void IdleEditor() override {
				if (mWindow)
					mWindow->FollowChild();
			}

			void OnEdit(PluginEvent::Kind kind, vst::ParamID id, f64 value);
			void OnRestartWanted(sdk::int32 flags) { mRestart.fetch_or(flags, std::memory_order_release); }
			void OnTouched() { mTouched.store(true, std::memory_order_release); }
			void OnEditorWanted() { mWantsEditor.store(true, std::memory_order_release); }
			sdk::tresult OnViewResized(sdk::IPlugView* view, sdk::ViewRect* size);
		protected:
			Status ApplyState(const PluginState& state) override;
			void Restart() override;
			void OnNewKeys(const std::vector<PluginParam>& before) override;
			void OnUpdate() override;
			Status AttachEditor(const EditorOptions& options) override;
			void DetachEditor() override;
			EditorClient& GetEditorClient() override { return *this; }
			void Run(ProcessContext& context) override;
		private:
			bool ReadParams();
			void ReadControllers();
			void ReadBuses();
			void Stop();
			void Flush();

			void BeginBlock();
			void Send(vst::ProcessData& data, vst::ProcessContext& time);
			void AddParam(u32 index, u32 frame, f64 value);
			void AddNote(const MIDIEvent& event, u32 frame);
			void AddController(const MIDIEvent& event);
			void ReceiveEvents(ProcessContext& context);

			void OnEditorClosed() override { CloseEditor(); }
			void OnEditorResized(i32 width, i32 height) override;
			std::array<i32, 2> FitEditorSize(i32 width, i32 height) override;
			void OnEditorScaled(f32 scale) override;

			sdk::IPtr<vst::IComponent> mComponent;
			sdk::IPtr<vst::IAudioProcessor> mProcessor;
			sdk::IPtr<vst::IEditController> mController;
			sdk::IPtr<vst::IConnectionPoint> mComponentEnd;
			sdk::IPtr<vst::IConnectionPoint> mControllerEnd;
			sdk::IPtr<ComponentHandler> mHandler;
			bool mSplit = false;
			bool mActive = false;

			sdk::IPtr<sdk::IPlugView> mView;
			sdk::IPtr<ViewFrame> mFrame;
			bool mAttached = false;
			bool mResizing = false;

			std::atomic<sdk::int32> mRestart{0};
			std::atomic<bool> mTouched{false};
			std::atomic<bool> mWantsEditor{false};
			ValueBoard mMoved;

			ValueBoard mWanted;

			struct Bus {
				u32 channels = 0;
				u32 first = 0;
			};
			struct Buses {
				std::vector<Bus> list;
				std::vector<vst::AudioBusBuffers> buffers;
				std::vector<f32*> channels;
				std::vector<f32> audio;
				i32 main = -1;
				i32 side = -1;
			};
			Buses mInputs;
			Buses mOutputs;
			bool mTakesNotes = false;
			bool mListens = false;
			vst3::ParameterChanges mChanges;
			vst3::ParameterChanges mMadeChanges;
			vst3::EventList mEvents{MIDIList::kCapacity + HeldNotes::kCapacity};
			vst3::EventList mMade{MIDIList::kCapacity};
			std::array<std::atomic<u32>, kChannels * kControllers> mControlled;
			f64 mBeat = 0.0;
			f64 mBeatsPerFrame = 0.0;
		};
	}

	std::shared_ptr<PluginInstance> OpenVST3(const PluginRef& ref, Status& status) {
		auto plugin = std::make_shared<VST3Plugin>(ref);
		status = plugin->Open();
		return status ? plugin : nullptr;
	}

	Status DescribeVST3(const std::filesystem::path& path, std::vector<PluginInfo>& out) {
		Status status;
		const vst3::Module* module = vst3::Module::Open(path, status);
		if (!module)
			return status;
		for (const vst3::Module::Class& entry : module->GetClasses())
			out.push_back(entry.info);
		return out.empty() ? Status::Error("no audio plugin in this file") : Status();
	}

	Status VST3Plugin::Open() {
		Status status;
		const vst3::Module* module = vst3::Module::Open(ResolvePluginPath(TextPath(mRef.path)), status);
		if (!module)
			return status;
		const vst3::Module::Class* entry = module->FindClass(mRef.classID);
		if (!entry)
			return Status::Error("the file doesn't have this plugin anymore");
		mRef.classID = entry->info.ref.classID;
		mRef.name = entry->info.ref.name;

		mComponent = module->Create<vst::IComponent>(entry->id);
		if (!mComponent || mComponent->initialize(vst3::GetHostContext()) != sdk::kResultOk) {
			mComponent = nullptr;
			return Status::Error("the plugin couldn't start");
		}
		mProcessor = sdk::U::cast<vst::IAudioProcessor>(mComponent.get());
		if (!mProcessor)
			return Status::Error("the plugin can't process audio");
		mController = sdk::U::cast<vst::IEditController>(mComponent.get());
		if (sdk::TUID id; !mController && mComponent->getControllerClassId(id) == sdk::kResultOk) {
			mController = module->Create<vst::IEditController>(id);
			if (mController && mController->initialize(vst3::GetHostContext()) != sdk::kResultOk)
				mController = nullptr;
			mSplit = mController != nullptr;
		}
		if (mController) {
			mHandler = sdk::owned(new ComponentHandler(*this));
			mController->setComponentHandler(mHandler.get());
			// connect before reading params, some plugins build them only then
			mComponentEnd = mSplit ? sdk::U::cast<vst::IConnectionPoint>(mComponent.get()) : nullptr;
			mControllerEnd = mSplit ? sdk::U::cast<vst::IConnectionPoint>(mController.get()) : nullptr;
			if (mComponentEnd && mControllerEnd) {
				mComponentEnd->connect(mControllerEnd.get());
				mControllerEnd->connect(mComponentEnd.get());
			}
			if (vst3::MemoryStream stream; mComponent->getState(&stream) == sdk::kResultOk) {
				stream.Rewind();
				mController->setComponentState(&stream);
			}
			// createView is the only real check (slow in some plugins)
			mHasEditor = true;
		}
		mRef.instrument = entry->info.ref.instrument || mComponent->getBusCount(vst::kEvent, vst::kInput) > 0 || (mComponent->getBusCount(vst::kAudio, vst::kInput) == 0 && mComponent->getBusCount(vst::kAudio, vst::kOutput) > 0);
		mHasNoteOutput = mComponent->getBusCount(vst::kEvent, vst::kOutput) > 0;
		mHasAudioOutput = mComponent->getBusCount(vst::kAudio, vst::kOutput) > 0;
		ReadParams();
		return {};
	}

	VST3Plugin::~VST3Plugin() {
		CloseEditor();
		if (!mComponent)
			return;
		Stop();
		if (mController)
			mController->setComponentHandler(nullptr);
		if (mComponentEnd && mControllerEnd) {
			mComponentEnd->disconnect(mControllerEnd.get());
			mControllerEnd->disconnect(mComponentEnd.get());
		}
		mComponentEnd = nullptr;
		mControllerEnd = nullptr;
		if (mHandler)
			mHandler->Detach();
		if (mSplit)
			mController->terminate();
		mController = nullptr;
		mProcessor = nullptr;
		mComponent->terminate();
	}

	bool VST3Plugin::ReadParams() {
		std::vector<PluginParam> params;
		std::map<vst::UnitID, std::string> units;
		if (const auto info = sdk::U::cast<vst::IUnitInfo>(mController.get())) {
			for (sdk::int32 i = 0; i < info->getUnitCount(); ++i) {
				if (vst::UnitInfo unit = {}; info->getUnitInfo(i, unit) == sdk::kResultOk && unit.id != vst::kRootUnitId)
					units[unit.id] = vst3::ToText(unit.name, 128);
			}
		}
		const sdk::int32 count = mController ? mController->getParameterCount() : 0;
		for (sdk::int32 i = 0; i < count; ++i) {
			vst::ParameterInfo info = {};
			if (mController->getParameterInfo(i, info) != sdk::kResultOk)
				continue;
			PluginParam param;
			param.key = info.id;
			for (usize at = 0; at < 128 && info.title[at] != 0; ++at)
				param.legacyName += (char)info.title[at];
			if (param.legacyName.empty())
				param.legacyName = std::format("Param {}", info.id);
			param.name = vst3::ToText(info.title, 128);
			if (param.name.empty())
				param.name = param.legacyName;
			param.unit = vst3::ToText(info.units, 128);
			if (const auto unit = units.find(info.unitId); unit != units.end())
				param.group = unit->second;
			param.initial = info.defaultNormalizedValue;
			param.steps = (u32)std::max(info.stepCount, 0);
			param.automatable = (info.flags & vst::ParameterInfo::kCanAutomate) != 0;
			param.hidden = (info.flags & (vst::ParameterInfo::kIsReadOnly | vst::ParameterInfo::kIsHidden)) != 0;
			param.preset = (info.flags & vst::ParameterInfo::kIsProgramChange) != 0;
			params.push_back(std::move(param));
		}
		const bool changed = SetParams(std::move(params));
		ReadControllers();
		return changed;
	}

	void VST3Plugin::OnNewKeys(const std::vector<PluginParam>& before) {
		std::vector<std::pair<ParamKey, f64>> wanted;
		mWanted.Take([&](u32 index, f64 value) { wanted.push_back({before[index].key, value}); });
		mWanted.Resize(GetParamCount());
		mMoved.Resize(GetParamCount());
		mChanges.Resize(GetParamCount());
		mMadeChanges.Resize(GetParamCount());
		for (std::atomic<u32>& index : mControlled)
			index.store(GetParamCount(), std::memory_order_relaxed);
		for (const auto& [key, value] : wanted)
			mWanted.Set(FindParam(key), value);
	}

	void VST3Plugin::ReadControllers() {
		const auto mapping = sdk::U::cast<vst::IMidiMapping>(mController.get());
		for (u32 channel = 0; mapping && channel < kChannels; ++channel) {
			for (u32 number = 0; number < kControllers; ++number) {
				vst::ParamID id = vst::kNoParamId;
				const bool mapped = mapping->getMidiControllerAssignment(0, (sdk::int16)channel, (vst::CtrlNumber)number, id) == sdk::kResultOk;
				mControlled[channel * kControllers + number].store(mapped ? FindParam(id) : GetParamCount(), std::memory_order_relaxed);
			}
		}
	}

	std::optional<std::string> VST3Plugin::Format(u32 index, f64 value) const {
		vst::String128 text = {};
		if (!mController || mController->getParamStringByValue(GetParams()[index].key, value, text) != sdk::kResultOk)
			return std::nullopt;
		std::string result = vst3::ToText(text, 128);
		const std::string& unit = GetParams()[index].unit;
		if (!unit.empty() && !result.empty() && !result.ends_with(unit))
			result += " " + unit;
		return result;
	}

	std::optional<f64> VST3Plugin::Parse(u32 index, const std::string& text) {
		vst::String128 wide = {};
		const std::u16string source = ToUTF16(text).substr(0, 127);
		std::copy(source.begin(), source.end(), wide);
		vst::ParamValue value = 0.0;
		if (!mController || mController->getParamValueByString(GetParams()[index].key, wide, value) != sdk::kResultOk)
			return std::nullopt;
		return std::clamp(value, 0.0, 1.0);
	}

	void VST3Plugin::Show(u32 index, f64 value) {
		if (mController)
			mController->setParamNormalized(GetParams()[index].key, value);
	}

	void VST3Plugin::SetValue(ParamKey key, f64 value) {
		const u32 index = FindParam(key);
		if (index == GetParamCount())
			return;
		mWanted.Set(index, value);
		Show(index, value);
	}

	// a device that is off/muted isn't processed, its processor would save old values
	void VST3Plugin::Flush() {
		if (!mActive || !mWanted.HasNews())
			return;
		const Claim claim(*this);
		while (mWanted.HasNews()) {
			BeginBlock();
			vst::ProcessData data;
			vst::ProcessContext time = {};
			time.sampleRate = mSampleRate;
			Send(data, time);
		}
	}

	PluginState VST3Plugin::SaveState() {
		Flush();
		PluginState state;
		if (vst3::MemoryStream stream; mComponent->getState(&stream) == sdk::kResultOk)
			state.data = stream.GetData();
		if (vst3::MemoryStream stream; mController && mController->getState(&stream) == sdk::kResultOk && stream.GetData() != state.data)
			state.controller = stream.GetData();
		return state;
	}

	Status VST3Plugin::ApplyState(const PluginState& state) {
		mWanted.Take([](u32, f64) {});
		mMoved.Take([](u32, f64) {});
		Status status;
		if (!state.data.empty()) {
			vst3::MemoryStream stream(state.data);
			const sdk::tresult result = mComponent->setState(&stream);
			if (result != sdk::kResultOk && result != sdk::kNotImplemented)
				status = Status::Error("the plugin couldn't read the saved state");
			stream.Rewind();
			if (mController)
				mController->setComponentState(&stream);
		}
		if (!state.controller.empty() && mController) {
			vst3::MemoryStream stream(state.controller);
			mController->setState(&stream);
		}
		mRestart.fetch_and(~(vst::kParamValuesChanged | vst::kParamTitlesChanged | vst::kMidiCCAssignmentChanged), std::memory_order_acq_rel);
		ReadParams();
		return status;
	}

	void VST3Plugin::ReadBuses() {
		const auto read = [&](vst::BusDirection direction, Buses& buses) {
			buses = {};
			const sdk::int32 count = std::max(mComponent->getBusCount(vst::kAudio, direction), 0);
			u32 channels = 0;
			for (sdk::int32 i = 0; i < count; ++i) {
				vst::BusInfo info = {};
				mComponent->getBusInfo(vst::kAudio, direction, i, info);
				Bus& bus = buses.list.emplace_back();
				bus.channels = (u32)std::clamp(info.channelCount, 0, 64);
				bus.first = channels;
				channels += bus.channels;
				if (info.busType == vst::kMain && buses.main < 0)
					buses.main = i;
				if (info.busType == vst::kAux && buses.side < 0)
					buses.side = i;
				// plugins listen to an active sidechain even if nothing is connected
				const bool isUsed = direction == vst::kOutput || i == buses.main || (i == buses.side && mListens);
				mComponent->activateBus(vst::kAudio, direction, i, isUsed && bus.channels > 0);
			}
			if (direction == vst::kOutput && buses.main < 0 && count > 0)
				buses.main = 0;
			buses.audio.assign((usize)channels * kBlockFrames, 0.0f);
			for (u32 i = 0; i < channels; ++i)
				buses.channels.push_back(buses.audio.data() + (usize)i * kBlockFrames);
			buses.buffers.resize(buses.list.size());
			for (usize i = 0; i < buses.list.size(); ++i) {
				buses.buffers[i].numChannels = (sdk::int32)buses.list[i].channels;
				buses.buffers[i].channelBuffers32 = buses.channels.data() + buses.list[i].first;
			}
		};
		read(vst::kInput, mInputs);
		read(vst::kOutput, mOutputs);
		for (const vst::BusDirection direction : {vst::kInput, vst::kOutput}) {
			for (sdk::int32 i = 0; i < mComponent->getBusCount(vst::kEvent, direction); ++i)
				mComponent->activateBus(vst::kEvent, direction, i, true);
		}
		mTakesNotes = mComponent->getBusCount(vst::kEvent, vst::kInput) > 0;
		mHasSidechain = mInputs.side >= 0;
	}

	void VST3Plugin::UseSidechain(bool on) {
		if (std::exchange(mListens, on) != on && mHasSidechain)
			RestartRunning();
	}

	void VST3Plugin::Stop() {
		if (!mActive)
			return;
		mActive = false;
		mProcessor->setProcessing(false);
		mComponent->setActive(false);
	}

	void VST3Plugin::Restart() {
		Stop();
		vst::ProcessSetup setup;
		setup.processMode = mOffline ? vst::kOffline : vst::kRealtime;
		setup.symbolicSampleSize = vst::kSample32;
		setup.maxSamplesPerBlock = kBlockFrames;
		setup.sampleRate = mSampleRate;
		mProcessor->setupProcessing(setup);

		std::vector<vst::SpeakerArrangement> arrangements[2];
		for (const vst::BusDirection direction : {vst::kInput, vst::kOutput}) {
			bool hasMain = false;
			for (sdk::int32 i = 0; i < mComponent->getBusCount(vst::kAudio, direction); ++i) {
				vst::SpeakerArrangement arrangement = vst::SpeakerArr::kStereo;
				vst::BusInfo info = {};
				mComponent->getBusInfo(vst::kAudio, direction, i, info);
				if (hasMain || info.busType != vst::kMain)
					mProcessor->getBusArrangement(direction, i, arrangement);
				hasMain |= info.busType == vst::kMain;
				arrangements[direction].push_back(arrangement);
			}
		}
		if (!arrangements[0].empty() || !arrangements[1].empty())
			mProcessor->setBusArrangements(arrangements[0].data(), (sdk::int32)arrangements[0].size(), arrangements[1].data(), (sdk::int32)arrangements[1].size());
		ReadBuses();

		mComponent->setActive(true);
		mProcessor->setProcessing(true);
		mActive = true;
		mLatency = mProcessor->getLatencySamples();
		// some plugins request a restart here again (endless damn loop)
		if ((mRestart.fetch_and(~kRestartFlags, std::memory_order_acq_rel) & vst::kReloadComponent) != 0)
			mRestart.fetch_or(vst::kParamTitlesChanged | vst::kParamValuesChanged, std::memory_order_release);
	}

	void VST3Plugin::OnEdit(PluginEvent::Kind kind, vst::ParamID id, f64 value) {
		if (kind == PluginEvent::Kind::Edit)
			ReportEdit(id, value);
		else if (IsPluginThread() && FindParam(id) < GetParamCount())
			Report(kind, id, GetValue(FindParam(id)));
	}

	void VST3Plugin::OnUpdate() {
		const sdk::int32 flags = mRestart.exchange(0, std::memory_order_acquire);
		if ((flags & kRestartFlags) != 0)
			RestartRunning();
		if ((flags & (vst::kReloadComponent | vst::kParamTitlesChanged)) != 0) {
			if (ReadParams())
				Report(PluginEvent::Kind::Params);
		} else if ((flags & vst::kMidiCCAssignmentChanged) != 0) {
			ReadControllers();
		}
		if ((flags & (vst::kReloadComponent | vst::kParamValuesChanged)) != 0)
			Report(PluginEvent::Kind::Values);
		if (mTouched.exchange(false, std::memory_order_acquire))
			Report(PluginEvent::Kind::Touched);
		if (mWantsEditor.exchange(false, std::memory_order_acquire))
			Report(PluginEvent::Kind::WantsEditor);
		mMoved.Take([&](u32 index, f64 value) { Show(index, value); });
	}

	void VST3Plugin::BeginBlock() {
		mChanges.Clear();
		mMadeChanges.Clear();
		mEvents.Clear();
		mMade.Clear();
		mWanted.Take([&](u32 index, f64 value) { AddParam(index, 0, value); });
	}

	void VST3Plugin::Send(vst::ProcessData& data, vst::ProcessContext& time) {
		data.processMode = mOffline ? vst::kOffline : vst::kRealtime;
		data.symbolicSampleSize = vst::kSample32;
		data.inputParameterChanges = &mChanges;
		data.outputParameterChanges = &mMadeChanges;
		data.inputEvents = &mEvents;
		data.outputEvents = &mMade;
		data.processContext = &time;
		mProcessor->process(data);
		for (u32 i = 0; i < mMadeChanges.GetCount(); ++i) {
			if (vst3::ValueQueue& queue = mMadeChanges.Get(i); queue.GetCount() > 0)
				mMoved.Set(FindParam(queue.GetID()), queue.GetLast());
		}
	}

	void VST3Plugin::AddParam(u32 index, u32 frame, f64 value) {
		if (index >= GetParamCount())
			return;
		if (vst3::ValueQueue* queue = mChanges.Open(GetKey(index)))
			queue->Add((i32)frame, value);
		else
			mWanted.Set(index, value);
	}

	void VST3Plugin::AddNote(const MIDIEvent& event, u32 frame) {
		if (!mTakesNotes)
			return;
		vst::Event out = {};
		out.sampleOffset = (sdk::int32)frame;
		out.ppqPosition = mBeat + frame * mBeatsPerFrame;
		const auto channel = (sdk::int16)(event.status & 0x0F);
		if (event.IsNoteOn()) {
			out.type = vst::Event::kNoteOnEvent;
			out.noteOn.channel = channel;
			out.noteOn.pitch = event.data1;
			out.noteOn.velocity = (f32)event.data2 / 127.0f;
			out.noteOn.noteId = event.note;
		} else if (event.IsNoteOff()) {
			out.type = vst::Event::kNoteOffEvent;
			out.noteOff.channel = channel;
			out.noteOff.pitch = event.data1;
			out.noteOff.velocity = (f32)event.data2 / 127.0f;
			out.noteOff.noteId = event.note;
		} else {
			out.type = vst::Event::kPolyPressureEvent;
			out.polyPressure.channel = channel;
			out.polyPressure.pitch = event.data1;
			out.polyPressure.pressure = (f32)event.data2 / 127.0f;
			out.polyPressure.noteId = -1;
		}
		mEvents.addEvent(out);
	}

	void VST3Plugin::AddController(const MIDIEvent& event) {
		u32 number = event.data1;
		f64 value = event.data2 / 127.0;
		if (event.GetKind() == 0xE0) {
			number = vst::kPitchBend;
			value = (event.data1 | event.data2 << 7) / 16383.0;
		} else if (event.GetKind() == 0xD0) {
			number = vst::kAfterTouch;
			value = event.data1 / 127.0;
		} else if (event.GetKind() != 0xB0) {
			return;
		}
		const u32 index = mControlled[(event.status & 0x0Fu) * kControllers + number].load(std::memory_order_relaxed);
		AddParam(index, event.frame, value);
		if (index < GetParamCount())
			mMoved.Set(index, value);
	}

	void VST3Plugin::Run(ProcessContext& context) {
		const PlayState& play = context.play;
		mBeat = play.beat;
		mBeatsPerFrame = play.playing ? play.GetBeatsPerFrame() : 0.0;

		BeginBlock();
		if (mRelease)
			mHeld.Release([&](const MIDIEvent& end) { AddNote(end, 0); });
		if (mCut) {
			mProcessor->setProcessing(false);
			mProcessor->setProcessing(true);
		}
		mRelease = false;
		mCut = false;
		for (const ParamEvent& event : context.params)
			AddParam(FindParam(event.key), event.frame, event.value);
		for (const MIDIEvent& event : context.notes) {
			mHeld.Follow(event);
			if (event.GetKind() <= 0xA0)
				AddNote(event, event.frame);
			else
				AddController(event);
		}

		vst::ProcessContext time = {};
		time.state = vst::ProcessContext::kTempoValid | vst::ProcessContext::kTimeSigValid | vst::ProcessContext::kProjectTimeMusicValid | vst::ProcessContext::kBarPositionValid | vst::ProcessContext::kCycleValid | vst::ProcessContext::kContTimeValid;
		if (play.playing)
			time.state |= vst::ProcessContext::kPlaying;
		if (play.looping)
			time.state |= vst::ProcessContext::kCycleActive;
		const f64 bar = play.signature.GetBeatsPerBar();
		time.sampleRate = play.sampleRate;
		time.projectTimeSamples = play.frame;
		time.continousTimeSamples = (sdk::int64)play.clock;
		time.projectTimeMusic = play.beat;
		time.barPositionMusic = std::floor(play.beat / bar) * bar;
		time.cycleStartMusic = play.loopStart;
		time.cycleEndMusic = play.loopEnd;
		time.tempo = play.bpm;
		time.timeSigNumerator = (sdk::int32)play.signature.numerator;
		time.timeSigDenominator = (sdk::int32)play.signature.denominator;

		const auto fill = [&](i32 at, const f32* left, const f32* right) {
			if (at < 0)
				return;
			const Bus& bus = mInputs.list[(usize)at];
			f32* const* channels = mInputs.channels.data() + bus.first;
			if (bus.channels == 1) {
				for (u32 i = 0; i < context.frames; ++i)
					channels[0][i] = (left[i] + right[i]) * 0.5f;
			}
			for (u32 channel = 0; channel < bus.channels && bus.channels > 1; ++channel) {
				if (channel < 2)
					std::copy_n(channel == 0 ? left : right, context.frames, channels[channel]);
				else
					std::fill_n(channels[channel], context.frames, 0.0f);
			}
			const auto isSilent = [&](const f32* audio) { return std::all_of(audio, audio + context.frames, [](f32 sample) { return sample == 0.0f; }); };
			const bool silent = isSilent(left) && isSilent(right);
			mInputs.buffers[(usize)at].silenceFlags = silent ? ~0ull >> (64 - std::clamp(bus.channels, 1u, 64u)) : 0;
		};
		constexpr f32 kSilence[kBlockFrames] = {};
		fill(mInputs.main, context.left, context.right);
		fill(mInputs.side, context.detector ? context.detector : kSilence, context.detector ? context.detector : kSilence);
		std::fill(mOutputs.audio.begin(), mOutputs.audio.end(), 0.0f);
		for (vst::AudioBusBuffers& buffers : mOutputs.buffers)
			buffers.silenceFlags = 0;

		vst::ProcessData data;
		data.numSamples = (sdk::int32)context.frames;
		data.numInputs = (sdk::int32)mInputs.buffers.size();
		data.numOutputs = (sdk::int32)mOutputs.buffers.size();
		data.inputs = mInputs.buffers.data();
		data.outputs = mOutputs.buffers.data();
		Send(data, time);

		if (mOutputs.main >= 0 && mOutputs.list[(usize)mOutputs.main].channels > 0) {
			const Bus& bus = mOutputs.list[(usize)mOutputs.main];
			std::copy_n(mOutputs.channels[bus.first], context.frames, context.left);
			std::copy_n(mOutputs.channels[bus.first + (bus.channels > 1 ? 1 : 0)], context.frames, context.right);
		}
		ReceiveEvents(context);
	}

	void VST3Plugin::ReceiveEvents(ProcessContext& context) {
		if (!context.made)
			return;
		for (u32 i = 0; i < mMade.GetCount(); ++i) {
			const vst::Event& event = mMade.Get(i);
			const u32 frame = (u32)std::clamp(event.sampleOffset, 0, (sdk::int32)context.frames - 1);
			const auto velocity = [](f32 level) { return (u8)std::clamp(std::lround(level * 127.0f), 0l, 127l); };
			MIDIEvent made;
			made.frame = frame;
			if (event.type == vst::Event::kNoteOnEvent) {
				made = MIDIEvent::NoteOn(frame, (u8)(event.noteOn.pitch & 127), std::max<u8>(velocity(event.noteOn.velocity), 1), -1);
				made.status |= (u8)(event.noteOn.channel & 15);
			} else if (event.type == vst::Event::kNoteOffEvent) {
				made = MIDIEvent::NoteOff(frame, (u8)(event.noteOff.pitch & 127), -1);
				made.status |= (u8)(event.noteOff.channel & 15);
			} else if (event.type == vst::Event::kLegacyMIDICCOutEvent) {
				const vst::LegacyMIDICCOutEvent& controller = event.midiCCOut;
				const auto first = (u8)(controller.value & 127);
				const auto second = (u8)(controller.value2 & 127);
				made.status = (u8)(0xB0 | (controller.channel & 15));
				made.data1 = controller.controlNumber;
				made.data2 = first;
				if (controller.controlNumber == vst::kPitchBend || controller.controlNumber == vst::kCtrlPolyPressure) {
					made.status = (u8)((controller.controlNumber == vst::kPitchBend ? 0xE0 : 0xA0) | (controller.channel & 15));
					made.data1 = first;
					made.data2 = second;
				} else if (controller.controlNumber == vst::kAfterTouch) {
					made.status = (u8)(0xD0 | (controller.channel & 15));
					made.data1 = first;
					made.data2 = 0;
				} else if (controller.controlNumber > 127) {
					continue;
				}
			} else {
				continue;
			}
			context.made->Add(made);
		}
	}

	sdk::tresult PLUGIN_API ComponentHandler::beginEdit(vst::ParamID id) {
		if (mPlugin)
			mPlugin->OnEdit(PluginEvent::Kind::Begin, id, 0.0);
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API ComponentHandler::performEdit(vst::ParamID id, vst::ParamValue value) {
		if (mPlugin)
			mPlugin->OnEdit(PluginEvent::Kind::Edit, id, value);
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API ComponentHandler::endEdit(vst::ParamID id) {
		if (mPlugin)
			mPlugin->OnEdit(PluginEvent::Kind::End, id, 0.0);
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API ComponentHandler::restartComponent(sdk::int32 flags) {
		if (mPlugin)
			mPlugin->OnRestartWanted(flags);
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API ComponentHandler::setDirty(sdk::TBool state) {
		if (mPlugin && state)
			mPlugin->OnTouched();
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API ComponentHandler::requestOpenEditor(sdk::FIDString) {
		if (mPlugin)
			mPlugin->OnEditorWanted();
		return sdk::kResultOk;
	}

	sdk::tresult PLUGIN_API ViewFrame::resizeView(sdk::IPlugView* view, sdk::ViewRect* size) {
		return mPlugin && view && size ? mPlugin->OnViewResized(view, size) : sdk::kInvalidArgument;
	}

	Status VST3Plugin::AttachEditor(const EditorOptions& options) {
		mView = mController ? sdk::owned(mController->createView(vst::ViewType::kEditor)) : nullptr;
		if (!mView || mView->isPlatformTypeSupported(kWindowType) != sdk::kResultOk) {
			mView = nullptr;
			mHasEditor = false;
			return Status::Error("the plugin has no window");
		}
		mFrame = sdk::owned(new ViewFrame(*this));
		mView->setFrame(mFrame.get());
		if (options.native)
			OnEditorScaled(mWindow->GetScale());
		sdk::ViewRect size;
		if (mView->getSize(&size) == sdk::kResultOk && size.getWidth() > 0 && size.getHeight() > 0)
			mWindow->Resize(size.getWidth(), size.getHeight());
		if (mView->attached(mWindow->GetHandle(), kWindowType) != sdk::kResultOk) {
			mView->setFrame(nullptr);
			mView = nullptr;
			mFrame->Detach();
			mFrame = nullptr;
			return Status::Error("the plugin couldn't open the window");
		}
		mAttached = true;
		mWindow->SetResizable(mView->canResize() == sdk::kResultTrue);
		if (mView->getSize(&size) == sdk::kResultOk && size.getWidth() > 0 && size.getHeight() > 0)
			mWindow->Resize(size.getWidth(), size.getHeight());
		return {};
	}

	void VST3Plugin::DetachEditor() {
		mAttached = false;
		mView->setFrame(nullptr);
		mView->removed();
		mView = nullptr;
		mFrame->Detach();
		mFrame = nullptr;
	}

	sdk::tresult VST3Plugin::OnViewResized(sdk::IPlugView* view, sdk::ViewRect* size) {
		if (!mWindow || mResizing)
			return sdk::kResultFalse;
		mResizing = true;
		mWindow->Resize(size->getWidth(), size->getHeight());
		mResizing = false;
		sdk::ViewRect now;
		if (view->getSize(&now) != sdk::kResultOk || now.getWidth() != size->getWidth() || now.getHeight() != size->getHeight())
			view->onSize(size);
		return sdk::kResultOk;
	}

	void VST3Plugin::OnEditorResized(i32 width, i32 height) {
		if (!mAttached || width <= 0 || height <= 0)
			return;
		sdk::ViewRect size;
		if (mView->getSize(&size) == sdk::kResultOk && size.getWidth() == width && size.getHeight() == height)
			return;
		size = sdk::ViewRect(0, 0, width, height);
		mView->onSize(&size);
	}

	std::array<i32, 2> VST3Plugin::FitEditorSize(i32 width, i32 height) {
		sdk::ViewRect size(0, 0, width, height);
		if (!mView || mView->checkSizeConstraint(&size) != sdk::kResultOk || size.getWidth() <= 0 || size.getHeight() <= 0)
			return {width, height};
		return {size.getWidth(), size.getHeight()};
	}

	void VST3Plugin::OnEditorScaled(f32 scale) {
		if (const auto support = sdk::U::cast<sdk::IPlugViewContentScaleSupport>(mView.get()))
			support->setContentScaleFactor(scale);
	}
}
