#include "Devices/Processor.h"

#include "Devices/Analyzer.h"
#include "Devices/AutoSidechain.h"
#include "Devices/BitCrusher.h"
#include "Devices/DeviceTypes.h"
#include "Devices/EQEight.h"
#include "Devices/Limiter.h"
#include "Devices/Phaser.h"

namespace daw {
	BuiltInProcessor::BuiltInProcessor(std::string_view typeID) {
		for (const ParamSpec& spec : FindDeviceType(typeID)->params)
			mValues.push_back(spec.initial);
	}

	void BuiltInProcessor::Prepare(f64 sampleRate) {
		mRate = sampleRate;
		PrepareBuffers();
		Reset();
	}

	void BuiltInProcessor::SetValue(ParamKey key, f64 value) {
		mValues[key] = value;
		mChanged = true;
	}

	void BuiltInProcessor::Reset() {
		ResetState();
		mChanged = true;
		mSnap = true;
	}

	void BuiltInProcessor::Process(ProcessContext& context) {
		usize next = 0;
		u32 at = 0;
		do {
			for (; next < context.params.size() && context.params[next].frame <= at; ++next)
				SetValue(context.params[next].key, context.params[next].value);
			if (mChanged) {
				UpdateValues(mSnap);
				mChanged = false;
				mSnap = false;
			}
			const u32 end = next < context.params.size() ? std::min(context.params[next].frame, context.frames) : context.frames;
			Render(context, at, end);
			at = end;
		} while (at < context.frames);
	}

	std::unique_ptr<Processor> MakeBuiltInProcessor(std::string_view typeID) {
		if (typeID == "BitCrusher")
			return std::make_unique<BitCrusherProcessor>();
		if (typeID == "Limiter")
			return std::make_unique<LimiterProcessor>();
		if (typeID == "AutoSidechain")
			return std::make_unique<AutoSidechainProcessor>();
		if (typeID == "Phaser")
			return std::make_unique<PhaserProcessor>();
		if (typeID == "EQEight")
			return std::make_unique<EQEightProcessor>();
		if (typeID == "Analyzer")
			return std::make_unique<AnalyzerProcessor>();
		return nullptr;
	}
}
