#pragma once

#include "Base/Types.h"
#include "DSP/Stretch.h"
#include "Media/Sample.h"
#include "Model/Clip.h"
#include "Time/TempoMap.h"

#include <memory>
#include <vector>

namespace daw {
	struct ProgramNote {
		i64 on = 0;
		i64 off = 0;
		NoteID id;
		u8 pitch = 0;
		u8 velocity = 0;
	};

	class FileMap : public dsp::SourceMap {
	public:
		FileMap() = default;
		FileMap(const Clip& clip, std::shared_ptr<const TempoMap> tempo, f64 sampleRate, u32 fileRate);

		f64 GetPosition(f64 frame) const override;
		f64 GetFrame(f64 position) const override;
		f64 GetSpeed(f64 frame) const;
		bool IsLinear() const { return !mTempo; }
	private:
		f64 mStart = 0.0;
		f64 mOrigin = 0.0;
		f64 mSpeed = 1.0;
		std::shared_ptr<const TempoMap> mTempo;
		f64 mStartBeat = 0.0;
		f64 mFramesPerBeat = 0.0;
		f64 mRate = 48000.0;
	};

	struct AudioProgram {
		Ref<Sample> sample;
		FileMap map;
		std::shared_ptr<const dsp::SincKernel> kernel;
		bool reversed = false;
		bool stretched = false;
		dsp::StretchSettings stretch;
		f32 gain = 1.0f;
		i64 fadeIn = 0;
		i64 fadeOut = 0;

		dsp::StretchSource GetSource() const;
		bool ContinuesInto(const AudioProgram& next, i64 boundary) const;
	};

	struct ClipProgram {
		ClipID id;
		i64 start = 0;
		i64 end = 0;
		std::vector<ProgramNote> notes;
		std::unique_ptr<AudioProgram> audio;
	};

	namespace programs {
		std::shared_ptr<const ClipProgram> Make(const Clip& clip, const Sequence* sequence, const Ref<Sample>& sample, const std::shared_ptr<const TempoMap>& tempo, f64 sampleRate);
	}
}
