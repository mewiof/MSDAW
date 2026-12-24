#pragma once

#include "Base/Types.h"

// VST 2.4 ABI written from the protocol (SDK can't be redistributed)

namespace daw::vst2 {
	struct Effect;

	enum class EffectOpcode : i32 {
		Open = 0,
		Close = 1,
		GetParameterLabel = 6,
		GetParameterDisplay = 7,
		GetParameterName = 8,
		SetSampleRate = 10,
		SetBlockSize = 11,
		MainsChanged = 12,
		EditorGetRect = 13,
		EditorOpen = 14,
		EditorClose = 15,
		EditorIdle = 19,
		GetChunk = 23,
		SetChunk = 24,
		ProcessEvents = 25,
		CanBeAutomated = 26,
		ParseParameter = 27,
		GetCategory = 35,
		GetEffectName = 45,
		GetVendorName = 47,
		GetVendorVersion = 49,
		CanDo = 51,
		GetNextShellPlugin = 70,
		StartProcess = 71,
		StopProcess = 72,
	};

	enum class HostOpcode : i32 {
		Automate = 0,
		Version = 1,
		CurrentID = 2,
		Idle = 3,
		WantsMIDI = 6,
		GetTime = 7,
		ProcessEvents = 8,
		IOChanged = 13,
		SizeWindow = 15,
		GetSampleRate = 16,
		GetBlockSize = 17,
		GetCurrentProcessLevel = 23,
		GetVendorName = 32,
		GetProductName = 33,
		GetVendorVersion = 34,
		CanDo = 37,
		GetLanguage = 38,
		GetDirectory = 41,
		UpdateDisplay = 42,
		BeginEdit = 43,
		EndEdit = 44,
	};

	using HostCallback = std::intptr_t (*)(Effect* effect, HostOpcode opcode, i32 index, std::intptr_t value, void* ptr, f32 opt);

	using PluginMain = Effect* (*)(HostCallback host);

	struct Effect {
		i32 magic;
		std::intptr_t (*dispatcher)(Effect* effect, EffectOpcode opcode, i32 index, std::intptr_t value, void* ptr, f32 opt);
		void (*processAccumulating)(Effect* effect, f32** inputs, f32** outputs, i32 frames);
		void (*setParameter)(Effect* effect, i32 index, f32 value);
		f32 (*getParameter)(Effect* effect, i32 index);
		i32 numPrograms;
		i32 numParameters;
		i32 numInputs;
		i32 numOutputs;
		i32 flags;
		std::intptr_t reserved1;
		std::intptr_t reserved2;
		i32 initialDelay;
		i32 realQualities;
		i32 offQualities;
		f32 ioRatio;
		void* object;
		void* user;
		i32 uniqueID;
		i32 version;
		void (*processReplacing)(Effect* effect, f32** inputs, f32** outputs, i32 frames);
		void (*processDoubleReplacing)(Effect* effect, f64** inputs, f64** outputs, i32 frames);
		char future[56];
	};

	struct Rect {
		i16 top;
		i16 left;
		i16 bottom;
		i16 right;
	};

	struct Event {
		i32 type;
		i32 byteSize;
		i32 deltaFrames;
		i32 flags;
		u8 data[16];
	};

	struct MIDIEvent {
		i32 type;
		i32 byteSize;
		i32 deltaFrames;
		i32 flags;
		i32 noteLength;
		i32 noteOffset;
		u8 message[4];
		i8 detune;
		u8 noteOffVelocity;
		u8 reserved1;
		u8 reserved2;
	};

	// numEvents entries (not 2)
	struct Events {
		i32 numEvents;
		std::intptr_t reserved;
		Event* events[2];
	};

	struct TimeInfo {
		f64 samplePosition;
		f64 sampleRate;
		f64 nanoseconds;
		f64 ppqPosition;
		f64 tempo;
		f64 barStartPosition;
		f64 cycleStartPosition;
		f64 cycleEndPosition;
		i32 timeSignatureNumerator;
		i32 timeSignatureDenominator;
		i32 smpteOffset;
		i32 smpteFrameRate;
		i32 samplesToNextClock;
		i32 flags;
	};

	inline constexpr i32 kEffectMagic = ('V' << 24) | ('s' << 16) | ('t' << 8) | 'P';

	inline constexpr i32 kEffectHasEditor = 1 << 0;
	inline constexpr i32 kEffectProgramChunks = 1 << 5;
	inline constexpr i32 kEffectIsSynth = 1 << 8;

	inline constexpr std::intptr_t kCategorySynth = 2;
	inline constexpr std::intptr_t kCategoryShell = 10;

	inline constexpr i32 kEventMIDI = 1;

	inline constexpr i32 kTransportChanged = 1 << 0;
	inline constexpr i32 kTransportPlaying = 1 << 1;
	inline constexpr i32 kTransportCycleActive = 1 << 2;
	inline constexpr i32 kPPQPositionValid = 1 << 9;
	inline constexpr i32 kTempoValid = 1 << 10;
	inline constexpr i32 kBarsValid = 1 << 11;
	inline constexpr i32 kCyclePositionValid = 1 << 12;
	inline constexpr i32 kTimeSignatureValid = 1 << 13;

	inline constexpr std::intptr_t kProcessLevelUser = 1;
	inline constexpr std::intptr_t kProcessLevelRealtime = 2;
	inline constexpr std::intptr_t kProcessLevelOffline = 4;
}
