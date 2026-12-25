#include "Host/VST2Types.h"
#include "TestPlugin.h"
#include "TestWindow.h"

#include <algorithm>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

using namespace daw;
using namespace daw::vst2;

namespace {
	constexpr i32 kParams = 4;

	struct Plugin {
		Effect effect = {};
		HostCallback host = nullptr;
		f32 values[kParams] = {1.0f, 0.5f, 0.0f, 0.25f};
		f32 steps[kParams] = {};
		std::bitset<128> keys;
		f32 thump = 0.0f;
		f32 noise = 0.0f;
		bool active = false;
		bool processing = false;
		void* view = nullptr;
		Rect rect = {0, 0, 200, 320};
		bool renamed = false;
		bool nags = false;
	};

	TestPluginLog sLog;
	Plugin* sPlugin = nullptr;

	bool IsNamed(const char* part) { return GetTestName().find(part) != std::string::npos; }

	std::intptr_t Ask(Plugin& plugin, HostOpcode opcode, i32 index = 0, std::intptr_t value = 0, void* ptr = nullptr, f32 opt = 0.0f) {
		return plugin.host(&plugin.effect, opcode, index, value, ptr, opt);
	}

	void ReceiveEvents(Plugin& plugin, const Events& events) {
		for (i32 i = 0; i < events.numEvents; ++i) {
			const auto& event = *(const vst2::MIDIEvent*)events.events[i];
			if (event.type != kEventMIDI || event.byteSize != sizeof(vst2::MIDIEvent))
				++sLog.mistakes;
			sLog.AddEvent(sLog.frames + event.deltaFrames, event.message[0], event.message[1], event.message[2], -1);
			const u8 kind = event.message[0] & 0xF0;
			if (kind == 0x80 || kind == 0x90)
				plugin.keys.set(event.message[1] & 127, kind == 0x90 && event.message[2] > 0);
		}
		static vst2::MIDIEvent sOut[256];
		static struct {
			i32 numEvents;
			std::intptr_t reserved;
			Event* events[256];
		} sList;
		sList.numEvents = 0;
		for (i32 i = 0; i < std::min(events.numEvents, 256); ++i) {
			sOut[i] = *(const vst2::MIDIEvent*)events.events[i];
			if ((sOut[i].message[0] & 0xE0) != 0x80)
				continue;
			sOut[i].message[1] += 12;
			sList.events[sList.numEvents++] = (Event*)&sOut[i];
		}
		if (sList.numEvents > 0)
			Ask(plugin, HostOpcode::ProcessEvents, 0, 0, &sList);
	}

	void Process(Effect* effect, f32** inputs, f32** outputs, i32 frames) {
		auto& plugin = *(Plugin*)effect->object;
		if (!plugin.active || !plugin.processing)
			++sLog.mistakes;
		if (const auto* time = (const TimeInfo*)Ask(plugin, HostOpcode::GetTime)) {
			sLog.playing = (time->flags & kTransportPlaying) != 0;
			sLog.cycling = (time->flags & kTransportCycleActive) != 0;
			sLog.changed += (time->flags & kTransportChanged) != 0;
			sLog.position = time->samplePosition;
			sLog.beat = time->ppqPosition;
			sLog.bar = time->barStartPosition;
			sLog.tempo = time->tempo;
			sLog.cycleStart = time->cycleStartPosition;
			sLog.cycleEnd = time->cycleEndPosition;
			sLog.numerator = time->timeSignatureNumerator;
			sLog.denominator = time->timeSignatureDenominator;
		}
		sLog.offline = Ask(plugin, HostOpcode::GetCurrentProcessLevel) == kProcessLevelOffline;
		for (i32 channel = 0; channel < effect->numOutputs; ++channel) {
			for (i32 i = 0; i < frames; ++i)
				outputs[channel][i] = inputs[channel][i] * plugin.values[0] + (f32)plugin.keys.count() * 0.1f * plugin.values[1] + inputs[2 + channel][i] * plugin.values[2] + plugin.noise * std::pow(0.996f, (f32)i);
		}
		plugin.noise *= std::pow(0.996f, (f32)frames);
		sLog.frames += frames;
		++sLog.blocks;
		sLog.shortestBlock = sLog.shortestBlock == 0 ? frames : std::min(sLog.shortestBlock, frames);
		sLog.longestBlock = std::max(sLog.longestBlock, frames);
	}

	std::intptr_t Dispatch(Effect* effect, EffectOpcode opcode, i32 index, std::intptr_t value, void* ptr, f32 opt) {
		auto& plugin = *(Plugin*)effect->object;
		const auto write = [&](const std::string& text) {
			std::memcpy(ptr, text.c_str(), text.size() + 1);
			return (std::intptr_t)1;
		};
		switch (opcode) {
		case EffectOpcode::Close:
			if (plugin.active)
				++sLog.mistakes;
			--sLog.instances;
			sPlugin = nullptr;
			delete &plugin;
			return 1;
		case EffectOpcode::GetParameterName: {
			constexpr const char* kNames[] = {"Gain", "Tone", "Side", "Spare"};
			return write(std::string(plugin.renamed ? "New " : "") + kNames[index]);
		}
		case EffectOpcode::GetParameterLabel:
			return write(index == 0 ? "%" : "");
		case EffectOpcode::GetParameterDisplay: {
			char text[32];
			std::snprintf(text, sizeof(text), "%.1f", plugin.values[index] * 100.0);
			return write(text);
		}
		case EffectOpcode::ParseParameter: {
			char* end = nullptr;
			const f32 number = std::strtof((const char*)ptr, &end);
			if (end == ptr)
				return 0;
			plugin.values[index] = number / 100.0f;
			return 1;
		}
		case EffectOpcode::SetSampleRate:
			sLog.sampleRate = opt;
			return 0;
		case EffectOpcode::SetBlockSize:
			sLog.maximumBlock = (i32)value;
			return 0;
		case EffectOpcode::MainsChanged:
			if (plugin.active == (value != 0))
				++sLog.mistakes;
			plugin.active = value != 0;
			++(plugin.active ? sLog.starts : sLog.stops);
			plugin.noise = plugin.thump;
			if (!plugin.active)
				plugin.keys.reset();
			else if (plugin.nags)
				Ask(plugin, HostOpcode::IOChanged);
			return 0;
		case EffectOpcode::StartProcess:
		case EffectOpcode::StopProcess:
			plugin.processing = opcode == EffectOpcode::StartProcess;
			if (!plugin.active)
				++sLog.mistakes;
			return 0;
		case EffectOpcode::EditorGetRect:
			*(Rect**)ptr = &plugin.rect;
			return 1;
		case EffectOpcode::EditorOpen:
			++sLog.editorsOpened;
			plugin.view = OpenTestWindow(ptr, plugin.rect.right, plugin.rect.bottom);
			return 1;
		case EffectOpcode::EditorClose:
			++sLog.editorsClosed;
			CloseTestWindow(plugin.view);
			plugin.view = nullptr;
			return 1;
		case EffectOpcode::GetChunk:
			if (index != 0)
				return 0;
			*(void**)ptr = plugin.values;
			return sizeof(plugin.values);
		case EffectOpcode::SetChunk:
			if (value != sizeof(plugin.values))
				return 0;
			std::memcpy(plugin.values, ptr, sizeof(plugin.values));
			for (i32 i = 0; i < kParams; ++i)
				Ask(plugin, HostOpcode::Automate, i, 0, nullptr, plugin.values[i]);
			return 1;
		case EffectOpcode::ProcessEvents:
			ReceiveEvents(plugin, *(const Events*)ptr);
			return 1;
		case EffectOpcode::GetCategory:
			return IsNamed("Shell") ? kCategoryShell : IsNamed("Synth") ? kCategorySynth : 1;
		case EffectOpcode::GetEffectName:
			return write(IsNamed("Synth") ? "Test Synth" : effect->uniqueID == 'tst2' ? "Test Second" : "Test Effect");
		case EffectOpcode::GetVendorName:
			return write("MSDAW Tests");
		case EffectOpcode::GetVendorVersion:
			return 1234;
		case EffectOpcode::CanDo:
			return std::strcmp((const char*)ptr, "sendVstMidiEvent") == 0 ? 1 : 0;
		case EffectOpcode::GetNextShellPlugin: {
			static i32 sNext = 0;
			constexpr const char* kNames[] = {"Test First", "Test Second"};
			if (sNext == 2)
				return sNext = 0;
			write(kNames[sNext]);
			return ++sNext == 1 ? 'tst1' : 'tst2';
		}
		default:
			return 0;
		}
	}

	void SetParameter(Effect* effect, i32 index, f32 value) {
		auto& plugin = *(Plugin*)effect->object;
		const f32 steps = plugin.steps[index];
		plugin.values[index] = steps > 0.0f ? std::round(value * steps) / steps : value;
		sLog.AddValue(sLog.frames, (std::uint32_t)index, value);
		Ask(plugin, HostOpcode::Automate, index, 0, nullptr, value);
	}

	f32 GetParameter(Effect* effect, i32 index) {
		return ((Plugin*)effect->object)->values[index];
	}
}

TEST_EXPORT TestPluginLog* TestGetLog() {
	return &sLog;
}

TEST_EXPORT void TestDo(TestPluginAct act, std::int32_t index, double value) {
	Plugin& plugin = *sPlugin;
	switch (act) {
	case TestPluginAct::Begin:
		Ask(plugin, HostOpcode::BeginEdit, index);
		break;
	case TestPluginAct::Edit:
		plugin.values[index] = (f32)value;
		Ask(plugin, HostOpcode::Automate, index, 0, nullptr, (f32)value);
		break;
	case TestPluginAct::End:
		Ask(plugin, HostOpcode::EndEdit, index);
		break;
	case TestPluginAct::LoadPreset:
		std::fill_n(plugin.values, kParams, (f32)value);
		Ask(plugin, HostOpcode::UpdateDisplay);
		break;
	case TestPluginAct::Drift:
		plugin.values[index] = (f32)value;
		break;
	case TestPluginAct::SetLatency:
		plugin.effect.initialDelay = (i32)value;
		Ask(plugin, HostOpcode::IOChanged);
		break;
	case TestPluginAct::Rename:
		plugin.renamed = true;
		Ask(plugin, HostOpcode::UpdateDisplay);
		break;
	case TestPluginAct::Shuffle:
	case TestPluginAct::Touch:
	case TestPluginAct::OnlySide:
	case TestPluginAct::AddField:
		break;
	case TestPluginAct::Resize:
		plugin.rect = {0, 0, (i16)value, (i16)index};
		ResizeTestWindow(plugin.view, index, (i32)value);
		Ask(plugin, HostOpcode::SizeWindow, index, (std::intptr_t)value);
		break;
	case TestPluginAct::Thump:
		plugin.thump = (f32)value;
		break;
	case TestPluginAct::Round:
		plugin.steps[index] = (f32)value;
		break;
	case TestPluginAct::Nag:
		plugin.nags = true;
		break;
	}
}

TEST_EXPORT Effect* VSTPluginMain(HostCallback host) {
	if (IsNamed("Crash"))
		*(volatile int*)nullptr = 1;
	while (IsNamed("Hang"))
		std::this_thread::sleep_for(std::chrono::seconds(1));
	if (host(nullptr, HostOpcode::Version, 0, 0, nullptr, 0.0f) < 2400)
		return nullptr;
	const std::intptr_t id = host(nullptr, HostOpcode::CurrentID, 0, 0, nullptr, 0.0f);
	auto* plugin = new Plugin();
	plugin->host = host;
	Effect& effect = plugin->effect;
	effect.magic = kEffectMagic;
	effect.dispatcher = Dispatch;
	effect.setParameter = SetParameter;
	effect.getParameter = GetParameter;
	effect.processReplacing = Process;
	effect.numPrograms = 1;
	effect.numParameters = kParams;
	effect.numInputs = 4;
	effect.numOutputs = IsNamed("Notes") ? 0 : 2;
	effect.flags = kEffectHasEditor | (IsNamed("Plain") ? 0 : kEffectProgramChunks) | (IsNamed("Synth") ? kEffectIsSynth : 0);
	effect.object = plugin;
	effect.uniqueID = id != 0 ? (i32)id : 'tst1';
	effect.version = 1;
	sPlugin = plugin;
	const i32 instances = sLog.instances + 1;
	sLog = {};
	sLog.instances = instances;
	return &effect;
}
