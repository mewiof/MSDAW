#include "Session/Recorder.h"

#include "Edit/ClipEdits.h"
#include "Edit/NoteEdits.h"

#include <algorithm>
#include <cmath>

namespace daw {
	namespace {
		constexpr f64 kShortest = 1.0 / 32.0;
	}

	void Recorder::Start(TrackID track, f64 beat) {
		mTrack = track;
		mStart = beat;
		mEnd = beat;
		mBeat = beat;
		mNotes.clear();
		mHeld.fill({});
	}

	void Recorder::EndNote(u8 pitch, f64 beat) {
		const NoteID held = std::exchange(mHeld[pitch], {});
		const auto note = std::ranges::find(mNotes, held, &Note::id);
		if (held && note != mNotes.end())
			note->duration = std::max(beat - note->start, kShortest);
	}

	void Recorder::Add(const LiveEvent& event) {
		if (!IsRecording() || !mEngine.IsPlaying() || event.event.data1 > 127)
			return;
		const f64 beat = mEngine.GetBeatAt(event.seconds);
		const u8 pitch = event.event.data1;
		if (event.event.IsNoteOn()) {
			EndNote(pitch, beat);
			Note note = {NoteID::New(), std::max(beat, mStart), kShortest, pitch, event.event.data2};
			mHeld[pitch] = note.id;
			mNotes.push_back(note);
		} else if (event.event.IsNoteOff()) {
			EndNote(pitch, beat);
		}
	}

	void Recorder::Update() {
		if (!IsRecording() || !mEngine.IsPlaying())
			return;
		const f64 beat = mEngine.GetBeat();
		if (beat < mBeat - 0.01) {
			for (u32 pitch = 0; pitch < mHeld.size(); ++pitch) {
				if (mHeld[pitch])
					EndNote((u8)pitch, mBeat);
			}
			mStart = std::min(mStart, beat);
		}
		mBeat = beat;
		mEnd = std::max(mEnd, beat);
		for (const NoteID held : mHeld) {
			if (!held)
				continue;
			if (const auto note = std::ranges::find(mNotes, held, &Note::id); note != mNotes.end())
				note->duration = std::max(beat - note->start, kShortest);
		}
	}

	ClipID Recorder::Stop() {
		const TrackID target = std::exchange(mTrack, {});
		for (u32 pitch = 0; pitch < mHeld.size(); ++pitch) {
			if (mHeld[pitch])
				EndNote((u8)pitch, mEnd);
		}
		const std::vector<Note> notes = std::exchange(mNotes, {});
		const Track* track = find::TrackByID(mDocument.Get(), target);
		if (notes.empty() || !track || !edits::AcceptsClips(*track))
			return {};
		const TempoMap tempo = MakeTempoMap(mDocument.Get());
		f64 last = 0.0;
		for (const Note& note : notes)
			last = std::max(last, note.GetEnd());
		const Clip* under = nullptr;
		for (const Ref<Clip>& clip : track->clips) {
			if (clip->GetMIDI() && clip->start <= mStart + curves::kBeatEpsilon && clips::GetEnd(*clip, tempo) > mStart + curves::kBeatEpsilon)
				under = clip.get();
		}
		const f64 bar = mDocument.Get().signature.GetBeatsPerBar();
		const auto toBars = [&](f64 beat) { return std::ceil(beat / bar - curves::kBeatEpsilon) * bar; };
		return mDocument.Apply("Record", [&](Draft& draft) {
			ClipID id;
			if (under) {
				id = under->id;
				const MIDIClip& window = *under->GetMIDI();
				const f64 zero = under->start - window.offset;
				if (last > under->start + window.length)
					edits::ResizeClipRight(draft, id, toBars(last), clips::kMinLength);
				for (Note note : notes) {
					note.start -= zero;
					edits::AddNote(draft, window.sequence, note);
				}
			} else {
				const f64 start = std::floor(mStart / bar + curves::kBeatEpsilon) * bar;
				std::vector<Note> moved = notes;
				for (Note& note : moved)
					note.start -= start;
				clips::SortNotes(moved);
				id = edits::AddMIDIClip(draft, target, start, std::max(toBars(last) - start, bar), track->name, std::move(moved));
			}
			return id;
		});
	}
}
