#include "Screen/ExportRange.h"

#include "Edit/ClipEdits.h"

namespace daw {
	BeatSpan screen::GetExportSpan(const Project& project, const ProjectView& view, ExportRange range) {
		switch (range) {
		case ExportRange::Loop:
			return {view.loopStart, view.loopEnd};
		case ExportRange::Selection:
			return {view.selectionStart, view.selectionEnd};
		default:
			return {0.0, edits::GetContentEnd(project)};
		}
	}

	ExportRange screen::GuessExportRange(const ProjectView& view) {
		return view.selectionEnd > view.selectionStart ? ExportRange::Selection : ExportRange::Song;
	}
}
