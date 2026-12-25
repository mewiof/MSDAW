#pragma once

#include "Engine/AudioEngine.h"
#include "Input/MIDIInput.h"
#include "Session/Document.h"

#include <array>
#include <vector>

namespace daw {
	class Recorder {
	public:
		Recorder(Document& document, AudioEngine& engine) : mDocument(document), mEngine(engine) {}

		void Start(TrackID track, f64 beat);
		ClipID Stop();
		void Drop();
		bool IsRecording() const { return (bool)mTrack; }
		TrackID GetTrack() const { return mTrack; }

		void Add(const LiveEvent& event);
		void Update(f64 seconds);
		bool HasNotes() const { return !mNotes.empty(); }
		ClipID Insert(Draft& draft) const;

		f64 GetStart() const { return mStart; }
		f64 GetEnd() const { return mEnd; }
		const std::vector<Note>& GetNotes() const { return mNotes; }
	private:
		void TakeEvents();
		void Follow(f64 beat, f64 seconds);
		void ExtendHeld();

		// played without a jump
		struct Pass {
			f64 start = 0.0;
			usize first = 0;
		};

		Document& mDocument;
		AudioEngine& mEngine;
		TrackID mTrack;
		f64 mStart = 0.0;
		f64 mEnd = 0.0;
		f64 mBeat = 0.0;
		f64 mSeconds = 0.0;
		std::vector<LiveEvent> mEvents;
		std::vector<Note> mNotes;
		std::vector<Pass> mPasses;
		std::array<NoteID, 128> mHeld{};
	};
}
