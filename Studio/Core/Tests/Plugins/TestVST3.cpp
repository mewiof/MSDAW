#include "TestPlugin.h"
#include "TestWindow.h"

#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "pluginterfaces/vst/vstspeaker.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {
	TestPluginLog sLog;
	std::thread::id sMainThread;
	bool sEntered = false;

	const FUID kEffectID(0x11111111, 0x22222222, 0x33333333, 0x44444441);
	const FUID kSynthID(0x11111111, 0x22222222, 0x33333333, 0x44444442);
	const FUID kControllerID(0x11111111, 0x22222222, 0x33333333, 0x44444443);

	constexpr ParamID kFirstParam = 1000;
	constexpr int32 kParams = 5;
	enum Param {
		Gain,
		Tone,
		Side,
		Wheel,
		Level
	};
	constexpr double kDefaults[kParams] = {1.0, 0.5, 0.0, 0.0, 0.0};
	double sSteps[kParams] = {};

	double Round(int32 param, double value) { return sSteps[param] > 0.0 ? std::round(value * sSteps[param]) / sSteps[param] : value; }

	void AskForRestart();

	void CheckMainThread() {
		if (std::this_thread::get_id() != sMainThread)
			++sLog.strays;
	}

	void Copy(const char16_t* from, TChar* to) {
		while ((*to++ = *from++) != 0) {
		}
	}

	class Component final : public U::Implements<U::Directly<IComponent, IAudioProcessor, IConnectionPoint>, U::Indirectly<IPluginBase>> {
	public:
		tresult PLUGIN_API initialize(FUnknown* context) override {
			mHost = U::cast<IHostApplication>(context);
			++sLog.instances;
			return mHost ? kResultOk : kResultFalse;
		}
		tresult PLUGIN_API terminate() override {
			if (mActive)
				++sLog.mistakes;
			--sLog.instances;
			mHost = nullptr;
			return kResultOk;
		}

		tresult PLUGIN_API connect(IConnectionPoint* other) override {
			TUID id;
			IMessage::iid.toTUID(id);
			IMessage* message = nullptr;
			if (mHost->createInstance(id, id, (void**)&message) != kResultOk)
				return kResultFalse;
			message->setMessageID("hello");
			message->getAttributes()->setInt("params", kParams);
			message->getAttributes()->setString("name", STR16("Test"));
			message->getAttributes()->setBinary("defaults", kDefaults, sizeof(kDefaults));
			other->notify(message);
			message->release();
			return kResultOk;
		}
		tresult PLUGIN_API disconnect(IConnectionPoint*) override { return kResultOk; }
		tresult PLUGIN_API notify(IMessage*) override { return kResultOk; }

		tresult PLUGIN_API getControllerClassId(TUID id) override {
			kControllerID.toTUID(id);
			return kResultOk;
		}
		tresult PLUGIN_API setIoMode(IoMode) override { return kNotImplemented; }
		int32 PLUGIN_API getBusCount(MediaType type, BusDirection direction) override {
			if (type == kEvent)
				return 1;
			return direction == kInput && !sOnlySide ? 2 : 1;
		}
		tresult PLUGIN_API getBusInfo(MediaType type, BusDirection direction, int32 index, BusInfo& info) override {
			const bool isSide = type == kAudio && direction == kInput && index == GetSide();
			info.mediaType = type;
			info.direction = direction;
			info.channelCount = type == kEvent ? 16 : 2;
			info.busType = isSide ? kAux : kMain;
			info.flags = isSide ? 0 : BusInfo::kDefaultActive;
			Copy(isSide ? u"Side" : u"Main", info.name);
			return kResultOk;
		}
		tresult PLUGIN_API getRoutingInfo(RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
		tresult PLUGIN_API activateBus(MediaType type, BusDirection direction, int32 index, TBool state) override {
			if (mActive)
				++sLog.mistakes;
			if (type == kAudio && direction == kInput && index == GetSide())
				sLog.sideActive = state;
			return kResultOk;
		}
		tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 inputCount, SpeakerArrangement* outputs, int32 outputCount) override {
			const bool fits = inputCount == GetSide() + 1 && outputCount == 1 && std::all_of(inputs, inputs + inputCount, [](SpeakerArrangement input) { return input == SpeakerArr::kStereo; }) && outputs[0] == SpeakerArr::kStereo;
			return fits ? kResultTrue : kResultFalse;
		}
		tresult PLUGIN_API getBusArrangement(BusDirection, int32, SpeakerArrangement& arrangement) override {
			arrangement = SpeakerArr::kStereo;
			return kResultOk;
		}
		tresult PLUGIN_API canProcessSampleSize(int32 size) override { return size == kSample32 ? kResultTrue : kResultFalse; }
		uint32 PLUGIN_API getLatencySamples() override { return sLatency; }
		uint32 PLUGIN_API getTailSamples() override { return kNoTail; }

		tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
			if (mActive)
				++sLog.mistakes;
			sLog.sampleRate = setup.sampleRate;
			sLog.maximumBlock = setup.maxSamplesPerBlock;
			sLog.offline = setup.processMode == kOffline;
			return kResultOk;
		}
		tresult PLUGIN_API setActive(TBool state) override {
			CheckMainThread();
			if (mActive == (state != 0))
				++sLog.mistakes;
			mActive = state != 0;
			++(mActive ? sLog.starts : sLog.stops);
			if (mActive && sNags)
				AskForRestart();
			return kResultOk;
		}
		tresult PLUGIN_API setProcessing(TBool state) override {
			if (!mActive || mProcessing == (state != 0))
				++sLog.mistakes;
			mProcessing = state != 0;
			if (!mProcessing) {
				mKeys.reset();
				++sLog.resets;
			}
			return kResultOk;
		}

		tresult PLUGIN_API process(ProcessData& data) override {
			if (!mActive || !mProcessing || !data.inputParameterChanges || !data.inputEvents || !data.processContext)
				++sLog.mistakes;
			const ProcessContext& time = *data.processContext;
			sLog.playing = (time.state & ProcessContext::kPlaying) != 0;
			sLog.cycling = (time.state & ProcessContext::kCycleActive) != 0;
			sLog.position = (double)time.projectTimeSamples;
			sLog.beat = time.projectTimeMusic;
			sLog.bar = time.barPositionMusic;
			sLog.tempo = time.tempo;
			sLog.cycleStart = time.cycleStartMusic;
			sLog.cycleEnd = time.cycleEndMusic;
			sLog.numerator = time.timeSigNumerator;
			sLog.denominator = time.timeSigDenominator;

			int32 next[kParams] = {};
			IParamValueQueue* queues[kParams] = {};
			for (int32 i = 0; i < data.inputParameterChanges->getParameterCount(); ++i) {
				IParamValueQueue* queue = data.inputParameterChanges->getParameterData(i);
				const ParamID param = queue->getParameterId() - kFirstParam;
				if (param >= kParams || queues[param]) {
					++sLog.mistakes;
					continue;
				}
				queues[param] = queue;
			}
			const auto apply = [&](int32 until) {
				for (int32 param = 0; param < kParams; ++param) {
					int32 offset = 0;
					ParamValue value = 0.0;
					while (queues[param] && queues[param]->getPoint(next[param], offset, value) == kResultOk && offset <= until) {
						sValues[param] = Round(param, value);
						sLog.AddValue(sLog.frames + until, kFirstParam + (uint32)param, value);
						++next[param];
					}
				}
			};
			if (data.numSamples == 0)
				apply(0);
			int32 event = 0;
			float loudest = 0.0f;
			for (int32 i = 0; i < data.numSamples; ++i) {
				apply(i);
				for (Event in = {}; data.inputEvents->getEvent(event, in) == kResultOk && in.sampleOffset <= i; ++event)
					Receive(in, data);
				for (int32 channel = 0; channel < 2; ++channel) {
					const float dry = sOnlySide ? 0.0f : data.inputs[0].channelBuffers32[channel][i];
					const float side = sLog.sideActive ? data.inputs[GetSide()].channelBuffers32[channel][i] : 0.0f;
					const float out = dry * (float)sValues[Gain] + (float)mKeys.count() * 0.1f * (float)sValues[Tone] + side * (float)sValues[Side];
					data.outputs[0].channelBuffers32[channel][i] = out;
					loudest = std::max(loudest, std::abs(out));
				}
			}
			int32 index = 0;
			if (IParamValueQueue* queue = data.outputParameterChanges ? data.outputParameterChanges->addParameterData(kFirstParam + Level, index) : nullptr)
				queue->addPoint(0, std::min(loudest, 1.0f), index);
			sLog.frames += data.numSamples;
			++sLog.blocks;
			sLog.shortestBlock = sLog.shortestBlock == 0 ? data.numSamples : std::min(sLog.shortestBlock, data.numSamples);
			sLog.longestBlock = std::max(sLog.longestBlock, data.numSamples);
			return kResultOk;
		}

		tresult PLUGIN_API setState(IBStream* state) override {
			CheckMainThread();
			double values[kParams] = {};
			int32 done = 0;
			if (state->read(values, sizeof(values), &done) != kResultOk || done != sizeof(values))
				return kResultFalse;
			std::copy_n(values, (int)kParams, sValues);
			return kResultOk;
		}
		tresult PLUGIN_API getState(IBStream* state) override {
			CheckMainThread();
			return state->write(sValues, sizeof(sValues), nullptr);
		}

		static double sValues[kParams];
		static uint32 sLatency;
		static bool sNags;
		static bool sOnlySide;
	private:
		static int32 GetSide() { return sOnlySide ? 0 : 1; }

		void Receive(const Event& in, ProcessData& data) {
			const int64 at = sLog.frames + in.sampleOffset;
			if (in.type == Event::kNoteOnEvent) {
				sLog.AddEvent(at, 0x90, in.noteOn.pitch, (int32)(in.noteOn.velocity * 127.0f + 0.5f), in.noteOn.noteId);
				mKeys.set(in.noteOn.pitch & 127);
			} else if (in.type == Event::kNoteOffEvent) {
				sLog.AddEvent(at, 0x80, in.noteOff.pitch, 0, in.noteOff.noteId);
				mKeys.reset(in.noteOff.pitch & 127);
			} else {
				sLog.AddEvent(at, 0xF0, in.type, 0, -1);
			}
			Event out = in;
			if (in.type == Event::kNoteOnEvent)
				out.noteOn.pitch += 12;
			else
				out.noteOff.pitch += 12;
			if (data.outputEvents)
				data.outputEvents->addEvent(out);
		}

		bool mActive = false;
		bool mProcessing = false;
		std::bitset<128> mKeys;
		IPtr<IHostApplication> mHost;
	};

	double Component::sValues[kParams];
	uint32 Component::sLatency = 0;
	bool Component::sNags = false;
	bool Component::sOnlySide = false;

	class Controller;
	Controller* sController = nullptr;

	class View final : public U::Implements<U::Directly<IPlugView, IPlugViewContentScaleSupport>> {
	public:
		tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override { return std::strcmp(type, SMTG_OS_LINUX ? kPlatformTypeX11EmbedWindowID : kPlatformTypeHWND) == 0 ? kResultTrue : kResultFalse; }
		tresult PLUGIN_API attached(void* parent, FIDString) override {
			++sLog.editorsOpened;
			mParent = parent;
			mChild = OpenTestWindow(parent, mSize.getWidth(), mSize.getHeight());
			return mChild ? kResultOk : kResultFalse;
		}
		tresult PLUGIN_API removed() override {
			++sLog.editorsClosed;
			if (mFrame)
				++sLog.mistakes;
			CloseTestWindow(mField);
			CloseTestWindow(mChild);
			mField = nullptr;
			mChild = nullptr;
			return kResultOk;
		}
		tresult PLUGIN_API onWheel(float) override { return kResultFalse; }
		tresult PLUGIN_API onKeyDown(char16, int16, int16) override { return kResultFalse; }
		tresult PLUGIN_API onKeyUp(char16, int16, int16) override { return kResultFalse; }
		tresult PLUGIN_API getSize(ViewRect* size) override {
			*size = mSize;
			return kResultOk;
		}
		tresult PLUGIN_API onSize(ViewRect* size) override {
			if (!mChild)
				++sLog.mistakes;
			mSize = *size;
			sLog.viewWidth = size->getWidth();
			sLog.viewHeight = size->getHeight();
			ResizeTestWindow(mChild, size->getWidth(), size->getHeight());
			return kResultOk;
		}
		tresult PLUGIN_API onFocus(TBool) override { return kResultOk; }
		tresult PLUGIN_API setFrame(IPlugFrame* frame) override {
			mFrame = frame;
			return kResultOk;
		}
		tresult PLUGIN_API canResize() override { return kResultTrue; }
		tresult PLUGIN_API checkSizeConstraint(ViewRect* size) override {
			size->right = size->left + size->getHeight() * 2;
			return kResultOk;
		}
		tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) override {
			sLog.scale = factor;
			return kResultOk;
		}

		void AskForSize(int32 width, int32 height) {
			ViewRect size(0, 0, width, height);
			if (mFrame)
				mFrame->resizeView(this, &size);
		}
		void AddField(int32 width, int32 height) { mField = OpenTestWindow(mParent, width, height); }
	private:
		ViewRect mSize{0, 0, 320, 160};
		IPlugFrame* mFrame = nullptr;
		void* mParent = nullptr;
		void* mChild = nullptr;
		void* mField = nullptr;
	};

	class Controller final : public U::Implements<U::Directly<IEditController, IConnectionPoint, IMidiMapping, IUnitInfo>, U::Indirectly<IPluginBase>> {
	public:
		Controller() { sController = this; }
		~Controller() override { sController = nullptr; }

		tresult PLUGIN_API initialize(FUnknown*) override { return kResultOk; }
		tresult PLUGIN_API terminate() override {
			if (mHandler)
				++sLog.mistakes;
			return kResultOk;
		}

		tresult PLUGIN_API connect(IConnectionPoint*) override { return kResultOk; }
		tresult PLUGIN_API disconnect(IConnectionPoint*) override { return kResultOk; }
		tresult PLUGIN_API notify(IMessage* message) override {
			int64 count = 0;
			TChar name[8] = {};
			const void* defaults = nullptr;
			uint32 size = 0;
			IAttributeList* attributes = message->getAttributes();
			if (std::strcmp(message->getMessageID(), "hello") != 0 || attributes->getInt("params", count) != kResultOk || attributes->getString("name", name, sizeof(name)) != kResultOk || attributes->getBinary("defaults", defaults, size) != kResultOk || size != sizeof(mValues))
				return kResultFalse;
			std::memcpy(mValues, defaults, size);
			mCount = (int32)count;
			return kResultOk;
		}

		tresult PLUGIN_API setComponentState(IBStream* state) override {
			double values[kParams] = {};
			int32 done = 0;
			if (state->read(values, sizeof(values), &done) != kResultOk || done != sizeof(values))
				return kResultFalse;
			std::copy_n(values, (int)kParams, mValues);
			return kResultOk;
		}
		tresult PLUGIN_API setState(IBStream* state) override { return state->read(&mPage, sizeof(mPage), nullptr); }
		tresult PLUGIN_API getState(IBStream* state) override { return state->write(&mPage, sizeof(mPage), nullptr); }

		int32 PLUGIN_API getParameterCount() override { return mCount; }
		tresult PLUGIN_API getParameterInfo(int32 index, ParameterInfo& info) override {
			constexpr const char16_t* kNames[] = {u"Gain", u"Tone", u"Side", u"Wheel", u"Level"};
			constexpr const char16_t* kNewNames[] = {u"New Gain", u"New Tone", u"New Side", u"New Wheel", u"New Level"};
			if (index < 0 || index >= mCount)
				return kInvalidArgument;
			const int32 param = mShuffled ? kParams - 1 - index : index;
			info = {};
			info.id = kFirstParam + (uint32)param;
			Copy(mRenamed ? kNewNames[param] : kNames[param], info.title);
			Copy(param == Gain ? u"%" : u"", info.units);
			info.defaultNormalizedValue = kDefaults[param];
			info.unitId = param == Tone ? 7 : kRootUnitId;
			info.stepCount = param == Side ? 4 : 0;
			info.flags = param == Level ? ParameterInfo::kIsReadOnly : ParameterInfo::kCanAutomate;
			return kResultOk;
		}
		tresult PLUGIN_API getParamStringByValue(ParamID, ParamValue value, String128 text) override {
			char narrow[32];
			std::snprintf(narrow, sizeof(narrow), "%.1f", value * 100.0);
			std::copy_n(narrow, std::strlen(narrow) + 1, text);
			return kResultOk;
		}
		tresult PLUGIN_API getParamValueByString(ParamID, TChar* text, ParamValue& value) override {
			std::string narrow;
			for (; *text; ++text)
				narrow += (char)*text;
			char* end = nullptr;
			const float number = std::strtof(narrow.c_str(), &end);
			if (end == narrow.c_str())
				return kResultFalse;
			value = number / 100.0;
			return kResultOk;
		}
		ParamValue PLUGIN_API normalizedParamToPlain(ParamID, ParamValue value) override { return value * 100.0; }
		ParamValue PLUGIN_API plainParamToNormalized(ParamID, ParamValue value) override { return value / 100.0; }
		ParamValue PLUGIN_API getParamNormalized(ParamID id) override { return id - kFirstParam < kParams ? mValues[id - kFirstParam] : 0.0; }
		tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override {
			CheckMainThread();
			if (id - kFirstParam >= kParams)
				return kInvalidArgument;
			mValues[id - kFirstParam] = Round((int32)(id - kFirstParam), value);
			return kResultOk;
		}
		tresult PLUGIN_API setComponentHandler(IComponentHandler* handler) override {
			mHandler = handler;
			return kResultOk;
		}
		IPlugView* PLUGIN_API createView(FIDString) override { return mView = new View(); }

		tresult PLUGIN_API getMidiControllerAssignment(int32 bus, int16 channel, CtrlNumber number, ParamID& id) override {
			if (bus != 0 || channel != 0 || number != kCtrlModWheel)
				return kResultFalse;
			id = kFirstParam + Wheel;
			return kResultOk;
		}

		int32 PLUGIN_API getUnitCount() override { return 2; }
		tresult PLUGIN_API getUnitInfo(int32 index, UnitInfo& info) override {
			info = {};
			info.id = index == 0 ? kRootUnitId : 7;
			info.parentUnitId = index == 0 ? kNoParentUnitId : kRootUnitId;
			info.programListId = kNoProgramListId;
			Copy(index == 0 ? u"Root" : u"Oscillator", info.name);
			return kResultOk;
		}
		int32 PLUGIN_API getProgramListCount() override { return 0; }
		tresult PLUGIN_API getProgramListInfo(int32, ProgramListInfo&) override { return kResultFalse; }
		tresult PLUGIN_API getProgramName(ProgramListID, int32, String128) override { return kResultFalse; }
		tresult PLUGIN_API getProgramInfo(ProgramListID, int32, Vst::CString, String128) override { return kResultFalse; }
		tresult PLUGIN_API hasProgramPitchNames(ProgramListID, int32) override { return kResultFalse; }
		tresult PLUGIN_API getProgramPitchName(ProgramListID, int32, int16, String128) override { return kResultFalse; }
		UnitID PLUGIN_API getSelectedUnit() override { return kRootUnitId; }
		tresult PLUGIN_API selectUnit(UnitID) override { return kResultOk; }
		tresult PLUGIN_API getUnitByBus(MediaType, BusDirection, int32, int32, UnitID&) override { return kResultFalse; }
		tresult PLUGIN_API setUnitProgramData(int32, int32, IBStream*) override { return kResultFalse; }

		void Do(TestPluginAct act, int32 index, double value) {
			const ParamID id = kFirstParam + (uint32)index;
			switch (act) {
			case TestPluginAct::Begin:
				mHandler->beginEdit(id);
				break;
			case TestPluginAct::Edit:
				mValues[index] = value;
				mHandler->performEdit(id, value);
				break;
			case TestPluginAct::End:
				mHandler->endEdit(id);
				break;
			case TestPluginAct::LoadPreset:
				std::fill_n(mValues, (int)kParams, value);
				std::fill_n(Component::sValues, (int)kParams, value);
				mHandler->restartComponent(kParamValuesChanged);
				break;
			case TestPluginAct::Drift:
				mValues[index] = value;
				Component::sValues[index] = value;
				break;
			case TestPluginAct::SetLatency:
				Component::sLatency = (uint32)value;
				mHandler->restartComponent(kLatencyChanged);
				break;
			case TestPluginAct::Rename:
				mRenamed = true;
				mHandler->restartComponent(kParamTitlesChanged);
				break;
			case TestPluginAct::Shuffle:
				mShuffled = !mShuffled;
				mCount = mShuffled ? kParams - 1 : kParams;
				mHandler->restartComponent(kParamTitlesChanged);
				break;
			case TestPluginAct::Touch:
				if (const auto more = U::cast<IComponentHandler2>(mHandler))
					more->setDirty(true);
				break;
			case TestPluginAct::Resize:
				mView->AskForSize(index, (int32)value);
				break;
			case TestPluginAct::Thump:
				break;
			case TestPluginAct::Round:
				sSteps[index] = value;
				break;
			case TestPluginAct::Nag:
				Component::sNags = true;
				break;
			case TestPluginAct::OnlySide:
				Component::sOnlySide = true;
				mHandler->restartComponent(kIoChanged);
				break;
			case TestPluginAct::AddField:
				mView->AddField(index, (int32)value);
				break;
			}
		}
		void AskForRestart() {
			if (mHandler)
				mHandler->restartComponent(kReloadComponent | kLatencyChanged);
		}
	private:
		int32 mCount = 0;
		double mValues[kParams] = {};
		int32 mPage = 3;
		bool mRenamed = false;
		bool mShuffled = false;
		IComponentHandler* mHandler = nullptr;
		View* mView = nullptr;
	};

	void AskForRestart() {
		if (sController)
			sController->AskForRestart();
	}

	class Factory final : public U::ImplementsNonDestroyable<U::Directly<IPluginFactory3>, U::Indirectly<IPluginFactory2, IPluginFactory>> {
	public:
		tresult PLUGIN_API getFactoryInfo(PFactoryInfo* info) override {
			*info = PFactoryInfo("MSDAW Tests", "", "", PFactoryInfo::kUnicode);
			return kResultOk;
		}
		int32 PLUGIN_API countClasses() override { return 3; }
		tresult PLUGIN_API getClassInfo(int32 index, PClassInfo* info) override {
			TUID id;
			GetID(index).toTUID(id);
			*info = PClassInfo(id, PClassInfo::kManyInstances, index == 2 ? kVstComponentControllerClass : kVstAudioEffectClass, kNames[index]);
			return kResultOk;
		}
		tresult PLUGIN_API getClassInfo2(int32 index, PClassInfo2* info) override {
			TUID id;
			GetID(index).toTUID(id);
			*info = PClassInfo2(id, PClassInfo::kManyInstances, index == 2 ? kVstComponentControllerClass : kVstAudioEffectClass, kNames[index], 0, index == 1 ? PlugType::kInstrumentSynth : PlugType::kFxDynamics, "", "1.2.3", kVstVersionString);
			return kResultOk;
		}
		tresult PLUGIN_API getClassInfoUnicode(int32 index, PClassInfoW* info) override {
			PClassInfo2 narrow;
			getClassInfo2(index, &narrow);
			info->fromAscii(narrow);
			return kResultOk;
		}
		tresult PLUGIN_API setHostContext(FUnknown* context) override { return context ? kResultOk : kResultFalse; }
		tresult PLUGIN_API createInstance(FIDString id, FIDString interfaceID, void** object) override {
			IPtr<FUnknown> made;
			if (FUnknownPrivate::iidEqual(id, kControllerID)) {
				made = owned((IEditController*)new Controller());
			} else {
				const int32 instances = sLog.instances;
				sLog = {};
				sLog.instances = instances;
				sMainThread = std::this_thread::get_id();
				sLog.mistakes = !sEntered;
				std::copy_n(kDefaults, (int)kParams, Component::sValues);
				std::fill_n(sSteps, (int)kParams, 0.0);
				Component::sLatency = 0;
				Component::sNags = false;
				Component::sOnlySide = false;
				made = owned((IComponent*)new Component());
			}
			return made->queryInterface(*(const TUID*)interfaceID, object);
		}
	private:
		static const FUID& GetID(int32 index) { return index == 0 ? kEffectID : index == 1 ? kSynthID : kControllerID; }

		static constexpr const char* kNames[] = {"Test Effect", "Test Synth", "Test Controller"};
	};
}

TEST_EXPORT TestPluginLog* TestGetLog() {
	return &sLog;
}

TEST_EXPORT void TestDo(TestPluginAct act, std::int32_t index, double value) {
	sController->Do(act, index, value);
}

TEST_EXPORT IPluginFactory* PLUGIN_API GetPluginFactory() {
	static Factory sFactory;
	return &sFactory;
}

TEST_EXPORT bool PLUGIN_API InitDll() {
	return sEntered = true;
}

TEST_EXPORT bool PLUGIN_API ModuleEntry(void* library) {
	return sEntered = library != nullptr;
}
