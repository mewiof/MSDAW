#pragma once

#include "Edit/Draft.h"

#include <unordered_map>
#include <vector>

namespace daw::edits {
	using NoteIDs = std::vector<NoteID>;

	inline constexpr f64 kMinNoteLength = 1.0 / 256.0;
	inline constexpr i32 kHighestPitch = 127;

	NoteID AddNote(Draft& draft, SequenceID sequence, Note note);
	void DeleteNotes(Draft& draft, SequenceID sequence, const NoteIDs& ids);

	void MoveNotes(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 beats, i32 semitones, f64 earliest = 0.0);
	void ResizeNotes(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 beats, f64 minLength = kMinNoteLength);
	void ResizeNotesLeft(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 beats, f64 minLength = kMinNoteLength);
	void SetVelocities(Draft& draft, SequenceID sequence, const std::unordered_map<NoteID, u8>& velocities);
	void OffsetVelocity(Draft& draft, SequenceID sequence, const NoteIDs& ids, i32 amount);

	void QuantizeNotes(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 step, f64 strength = 1.0, f64 phase = 0.0);
	void MakeLegato(Draft& draft, SequenceID sequence, const NoteIDs& ids);

	std::vector<Note> CopyNotes(const Sequence& sequence, const NoteIDs& ids);
	std::vector<Note> CollectNotes(const Project& project, const std::vector<ClipID>& ids);
	NoteIDs PasteNotes(Draft& draft, SequenceID sequence, const std::vector<Note>& notes, f64 beat);
	NoteIDs DuplicateNotes(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 step);
}
