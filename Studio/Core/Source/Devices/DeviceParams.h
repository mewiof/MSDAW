#pragma once

#include "Base/Types.h"
#include "Model/Curve.h"

#include <array>

namespace daw {
	inline constexpr std::array<f64, 11> kDivisionBeats = {32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 0.125};
}

namespace daw::bitcrusher {
	enum Param : ParamKey {
		Bits,
		Downsample,
		Drive
	};
}

namespace daw::limiter {
	enum Param : ParamKey {
		Gain,
		Ceiling,
		Release,
		Lookahead
	};
	inline constexpr f64 kMaxLookaheadMs = 10.0;
}

namespace daw::autosidechain {
	enum Param : ParamKey {
		Mode,
		Rate,
		Amount,
		Threshold,
		Ratio,
		Knee,
		Depth,
		Attack,
		Hold,
		Release,
		Curve,
		HighPass,
		LowPass
	};
	enum Modes : u32 {
		Follow,
		Duck,
		Free
	};
	inline constexpr std::array<f64, 7> kRateBeats = {4.0, 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 0.125};
}

namespace daw::phaser {
	enum Param : ParamKey {
		Poles,
		Spacing,
		Color,
		DryWet,
		Frequency,
		Feedback,
		EnvelopeAmount,
		EnvelopeAttack,
		EnvelopeRelease,
		LFOAmount,
		LFOShape,
		LFOSync,
		LFORate,
		LFODivision,
		LFOStereo,
		LFOPhase,
		LFOSpin
	};
	enum Spacings : u32 {
		Earth,
		Space
	};
	enum Shapes : u32 {
		Sine,
		Triangle,
		Saw,
		Square,
		Random
	};
	enum StereoModes : u32 {
		StereoPhase,
		StereoSpin
	};
	inline constexpr u32 kMaxPoles = 12;
}

namespace daw::modulator {
	enum Param : ParamKey {
		Mode,
		Division,
		Steps,
		ShapeA,
		ShapeB,
		Sync,
		Restart,
		Rate,
		XFade,
		Depth,
		Offset,
		Glide,
		Phase,
		Attack,
		Decay,
		Envelope
	};
	enum Modes : u32 {
		LFO,
		Performer,
		Stepper
	};
	enum Shapes : u32 {
		Sine,
		Triangle,
		SawDown,
		SawUp,
		Square,
		Random
	};
	enum StepCurves : u32 {
		Silent,
		Hold,
		RampUp,
		RampDown,
		ExpRise,
		ExpFall,
		CurveTriangle,
		Hump,
		Pulse,
		Double,
		StairUp,
		StairDown,
		StepCurveCount
	};
}

namespace daw::eqeight {
	inline constexpr u32 kBands = 8;
	inline constexpr u32 kSets = 2;

	enum BandField : u32 {
		Frequency,
		Gain,
		Q,
		Type,
		On,
		BandFieldCount
	};
	enum Param : ParamKey {
		Mode = kBands * kSets * BandFieldCount,
		AdaptQ,
		Scale,
		OutputGain,
		Oversample
	};
	enum Types : u32 {
		LowCut48,
		LowCut12,
		LowShelf,
		Bell,
		Notch,
		HighShelf,
		HighCut12,
		HighCut48
	};
	enum Modes : u32 {
		Stereo,
		LeftRight,
		MidSide
	};

	constexpr ParamKey BandParam(u32 set, u32 band, BandField field) {
		return (set * kBands + band) * BandFieldCount + field;
	}
}

namespace daw::rack {
	constexpr ParamKey MacroParam(u32 macro) { return macro; }
}
