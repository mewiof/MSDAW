#include "Session/Recorder.h"

#include "Edit/TakeEdits.h"

#include <algorithm>

namespace daw {
	using edits::kShortestTaken;

	void Recorder::Start(TrackID track, f64 beat) {
		Drop();
		mTrack = track;
		mStart = beat;
		mEnd = beat;
		mBeat = beat;
		mPasses.push_back({beat, 0});
	}

	void Recorder::Drop() {
		mTrack = {};
		mEvents.clear();
		mNotes.clear();
		mPasses.clear();
		mHeld.fill({});
	}

	void Recorder::Add(const LiveEvent& event) {
		// placed in Update, the engine doesn't know the newest jump yet
		if (IsRecording() && mEngine.IsPlaying() && event.event.data1 <= 127 && (event.event.IsNoteOn() || event.event.IsNoteOff()))
			mEvents.push_back(event);
	}

	void Recorder::ExtendHeld() {
		for (const NoteID held : mHeld) {
			if (!held)
				continue;
			if (const auto note = std::ranges::find(mNotes, held, &Note::id); note != mNotes.end())
				note->duration = std::max(mBeat - note->start, kShortestTaken);
		}
	}

	void Recorder::Follow(f64 beat, f64 seconds) {
		constexpr f64 kBack = 0.05;
		constexpr f64 kAhead = 1.0;
		const f64 passed = seconds - std::exchange(mSeconds, seconds);
		if (beat < mBeat - kBack || beat > mBeat + passed * kMaxBPM / 60.0 + kAhead) {
			mHeld.fill({});
			mPasses.push_back({beat, mNotes.size()});
		}
		mBeat = beat;
		mStart = std::min(mStart, beat);
		mEnd = std::max(mEnd, beat);
		ExtendHeld();
	}

	void Recorder::TakeEvents() {
		for (const LiveEvent& event : std::exchange(mEvents, {})) {
			const f64 seconds = std::max(event.seconds, mSeconds);
			Follow(mEngine.GetBeatAt(seconds), seconds);
			NoteID& held = mHeld[event.event.data1];
			held = {};
			if (event.event.IsNoteOn()) {
				held = NoteID::New();
				mNotes.push_back({held, mBeat, kShortestTaken, event.event.data1, event.event.data2});
			}
		}
	}

	void Recorder::Update(f64 seconds) {
		if (!IsRecording() || !mEngine.IsPlaying()) {
			mSeconds = seconds;
			return;
		}
		TakeEvents();
		Follow(mEngine.GetBeat(), seconds);
	}

	ClipID Recorder::Insert(Draft& draft) const {
		ClipID clip;
		for (usize i = 0; i < mPasses.size(); ++i) {
			const usize end = i + 1 < mPasses.size() ? mPasses[i + 1].first : mNotes.size();
			const std::vector<Note> notes(mNotes.begin() + (i64)mPasses[i].first, mNotes.begin() + (i64)end);
			const ClipID used = edits::InsertTake(draft, mTrack, notes, mPasses[i].start);
			clip = clip ? clip : used;
		}
		return clip;
	}

	ClipID Recorder::Stop() {
		TakeEvents();
		const ClipID clip = HasNotes() ? mDocument.Apply("Record", [&](Draft& draft) { return Insert(draft); }) : ClipID();
		Drop();
		return clip;
	}
}
