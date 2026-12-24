#include "Edit/NoteEdits.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace daw::edits {
	class Picked {
	public:
		explicit Picked(const NoteIDs& ids) : mIDs(ids.begin(), ids.end()) {}
		bool operator()(const Note& note) const { return mIDs.contains(note.id); }
	private:
		std::unordered_set<NoteID> mIDs;
	};

	template <typename Edit>
	static void EditNotes(Draft& draft, SequenceID sequenceID, const NoteIDs& ids, Edit&& edit) {
		Sequence* sequence = draft.EditSequence(sequenceID);
		if (!sequence)
			return;
		const Picked isPicked(ids);
		for (Note& note : sequence->notes) {
			if (isPicked(note))
				edit(note);
		}
		clips::SortNotes(sequence->notes);
	}

	NoteID AddNote(Draft& draft, SequenceID sequenceID, Note note) {
		Sequence* sequence = draft.EditSequence(sequenceID);
		if (!sequence)
			return {};
		note.id = NoteID::New();
		note.duration = std::max(note.duration, kMinNoteLength);
		sequence->notes.push_back(note);
		clips::SortNotes(sequence->notes);
		return note.id;
	}

	void DeleteNotes(Draft& draft, SequenceID sequenceID, const NoteIDs& ids) {
		if (Sequence* sequence = draft.EditSequence(sequenceID))
			std::erase_if(sequence->notes, Picked(ids));
	}

	void MoveNotes(Draft& draft, SequenceID sequenceID, const NoteIDs& ids, f64 beats, i32 semitones, f64 earliest) {
		const Sequence* sequence = find::SequenceByID(draft.Get(), sequenceID);
		if (!sequence)
			return;
		const Picked isPicked(ids);
		f64 first = INFINITY;
		i32 lowest = kHighestPitch;
		i32 highest = 0;
		for (const Note& note : sequence->notes) {
			if (!isPicked(note))
				continue;
			first = std::min(first, note.start);
			lowest = std::min<i32>(lowest, note.pitch);
			highest = std::max<i32>(highest, note.pitch);
		}
		if (first == INFINITY)
			return;
		beats = std::max(beats, std::min(earliest - first, 0.0));
		semitones = std::clamp(semitones, -lowest, kHighestPitch - highest);
		if (beats == 0.0 && semitones == 0)
			return;
		EditNotes(draft, sequenceID, ids, [&](Note& note) {
			note.start += beats;
			note.pitch = (u8)(note.pitch + semitones);
		});
	}

	void ResizeNotes(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 beats, f64 minLength) {
		EditNotes(draft, sequence, ids, [&](Note& note) { note.duration = std::max({note.duration + beats, std::min(minLength, note.duration), kMinNoteLength}); });
	}

	void ResizeNotesLeft(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 beats, f64 minLength) {
		EditNotes(draft, sequence, ids, [&](Note& note) {
			const f64 end = note.GetEnd();
			const f64 latest = end - std::max(std::min(minLength, note.duration), kMinNoteLength);
			note.start = std::clamp(note.start + beats, 0.0, std::max(latest, 0.0));
			note.duration = end - note.start;
		});
	}

	void SetVelocities(Draft& draft, SequenceID sequenceID, const std::unordered_map<NoteID, u8>& velocities) {
		Sequence* sequence = draft.EditSequence(sequenceID);
		if (!sequence)
			return;
		for (Note& note : sequence->notes) {
			if (const auto found = velocities.find(note.id); found != velocities.end())
				note.velocity = std::clamp<u8>(found->second, 1, 127);
		}
	}

	void OffsetVelocity(Draft& draft, SequenceID sequence, const NoteIDs& ids, i32 amount) {
		EditNotes(draft, sequence, ids, [&](Note& note) { note.velocity = (u8)std::clamp(note.velocity + amount, 1, 127); });
	}

	void QuantizeNotes(Draft& draft, SequenceID sequence, const NoteIDs& ids, f64 step, f64 strength, f64 phase) {
		if (step <= 0.0)
			return;
		EditNotes(draft, sequence, ids, [&](Note& note) {
			const f64 line = std::round((note.start - phase) / step) * step + phase;
			note.start = std::max(note.start + (line - note.start) * std::clamp(strength, 0.0, 1.0), 0.0);
		});
	}

	void MakeLegato(Draft& draft, SequenceID sequenceID, const NoteIDs& ids) {
		const Sequence* sequence = find::SequenceByID(draft.Get(), sequenceID);
		if (!sequence)
			return;
		const Picked isPicked(ids);
		std::vector<f64> starts;
		for (const Note& note : sequence->notes) {
			if (isPicked(note))
				starts.push_back(note.start);
		}
		EditNotes(draft, sequenceID, ids, [&](Note& note) {
			const auto next = std::upper_bound(starts.begin(), starts.end(), note.start + kMinNoteLength);
			if (next != starts.end())
				note.duration = *next - note.start;
		});
	}

	std::vector<Note> CopyNotes(const Sequence& sequence, const NoteIDs& ids) {
		const Picked isPicked(ids);
		std::vector<Note> copies;
		for (const Note& note : sequence.notes) {
			if (isPicked(note))
				copies.push_back(note);
		}
		const f64 first = copies.empty() ? 0.0 : copies.front().start;
		for (Note& note : copies)
			note.start -= first;
		return copies;
	}

	std::vector<Note> CollectNotes(const Project& project, const std::vector<ClipID>& ids) {
		f64 first = INFINITY;
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(project, id);
			if (place && place.clip->GetMIDI())
				first = std::min(first, place.clip->start);
		}
		std::vector<Note> notes;
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(project, id);
			const MIDIClip* midi = place ? place.clip->GetMIDI() : nullptr;
			const Sequence* sequence = midi ? find::SequenceByID(project, midi->sequence) : nullptr;
			if (!sequence)
				continue;
			for (Note note : sequence->notes) {
				note.start -= midi->offset;
				if (note.start < 0.0 || note.start >= midi->length)
					continue;
				note.duration = std::min(note.duration, midi->length - note.start);
				note.start += place.clip->start - first;
				notes.push_back(note);
			}
		}
		clips::SortNotes(notes);
		return notes;
	}

	NoteIDs PasteNotes(Draft& draft, SequenceID sequenceID, const std::vector<Note>& notes, f64 beat) {
		Sequence* sequence = draft.EditSequence(sequenceID);
		NoteIDs pasted;
		if (!sequence)
			return pasted;
		for (Note note : notes) {
			note.id = NoteID::New();
			note.start = std::max(note.start + beat, 0.0);
			sequence->notes.push_back(note);
			pasted.push_back(note.id);
		}
		clips::SortNotes(sequence->notes);
		return pasted;
	}

	NoteIDs DuplicateNotes(Draft& draft, SequenceID sequenceID, const NoteIDs& ids, f64 step) {
		const Sequence* sequence = find::SequenceByID(draft.Get(), sequenceID);
		if (!sequence)
			return {};
		const Picked isPicked(ids);
		f64 first = INFINITY;
		f64 last = 0.0;
		for (const Note& note : sequence->notes) {
			if (isPicked(note)) {
				first = std::min(first, note.start);
				last = std::max(last, note.GetEnd());
			}
		}
		if (first == INFINITY)
			return {};
		const std::vector<Note> notes = CopyNotes(*sequence, ids);
		const f64 span = step > 0.0 ? std::ceil((last - first) / step - 1e-6) * step : last - first;
		return PasteNotes(draft, sequenceID, notes, first + span);
	}
}
