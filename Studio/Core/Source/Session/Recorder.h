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
		void Drop() { mTrack = {}; }
		bool IsRecording() const { return (bool)mTrack; }
		TrackID GetTrack() const { return mTrack; }

		void Add(const LiveEvent& event);
		void Update();

		f64 GetStart() const { return mStart; }
		f64 GetEnd() const { return mEnd; }
		const std::vector<Note>& GetNotes() const { return mNotes; }
	private:
		void EndNote(u8 pitch, f64 beat);

		Document& mDocument;
		AudioEngine& mEngine;
		TrackID mTrack;
		f64 mStart = 0.0;
		f64 mEnd = 0.0;
		f64 mBeat = 0.0;
		std::vector<Note> mNotes;
		std::array<NoteID, 128> mHeld{};
	};
}
