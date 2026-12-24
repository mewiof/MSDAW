#pragma once

#include "Model/Project.h"
#include "Model/View.h"

namespace daw {
	enum class ExportRange : u8 {
		Song,
		Loop,
		Selection
	};

	struct BeatSpan {
		f64 start = 0.0;
		f64 end = 0.0;

		bool IsEmpty() const { return end <= start; }
	};

	namespace screen {
		BeatSpan GetExportSpan(const Project& project, const ProjectView& view, ExportRange range);
		ExportRange GuessExportRange(const ProjectView& view);
	}
}
