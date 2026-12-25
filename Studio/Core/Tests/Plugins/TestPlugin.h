#pragma once

#include <cstdint>

#ifdef _WIN32
#define TEST_EXPORT extern "C" __declspec(dllexport)
#else
#define TEST_EXPORT extern "C" __attribute__((visibility("default")))
#endif

struct TestPluginLog {
	struct Event {
		std::int64_t at;
		std::int32_t status;
		std::int32_t data1;
		std::int32_t data2;
		std::int32_t note;
	};
	struct Value {
		std::int64_t at;
		std::uint32_t id;
		double value;
	};

	std::int32_t instances;
	std::int64_t frames;
	std::int32_t blocks;
	std::int32_t shortestBlock;
	std::int32_t longestBlock;
	std::int32_t starts;
	std::int32_t stops;
	std::int32_t resets;
	std::int32_t mistakes;

	double sampleRate;
	std::int32_t maximumBlock;
	std::int32_t offline;

	std::int32_t playing;
	std::int32_t cycling;
	std::int32_t changed;
	double position;
	double beat;
	double bar;
	double tempo;
	double cycleStart;
	double cycleEnd;
	std::int32_t numerator;
	std::int32_t denominator;
	std::int32_t sideActive;

	std::int32_t eventCount;
	Event events[1024];
	std::int32_t valueCount;
	Value values[4096];
	std::int32_t strays;

	std::int32_t editorsOpened;
	std::int32_t editorsClosed;
	float scale;
	std::int32_t viewWidth;
	std::int32_t viewHeight;

	void AddEvent(std::int64_t at, std::int32_t status, std::int32_t data1, std::int32_t data2, std::int32_t note) {
		if (eventCount < 1024)
			events[eventCount++] = {at, status, data1, data2, note};
	}
	void AddValue(std::int64_t at, std::uint32_t id, double value) {
		if (valueCount < 4096)
			values[valueCount++] = {at, id, value};
	}
};

enum class TestPluginAct : std::int32_t {
	Begin,
	Edit,
	End,
	LoadPreset,
	Drift,
	SetLatency,
	Rename,
	Shuffle,
	Touch,
	Resize,
	Thump,
	Round,
	Nag,
	OnlySide,
	AddField
};

using TestPluginGetLog = TestPluginLog* (*)();
using TestPluginDo = void (*)(TestPluginAct act, std::int32_t index, double value);
