#include "Engine/Sequencer.h"

#include <algorithm>

namespace daw {
	static u32 FindStart(const TrackRuntime& track, i32 tag) {
		for (const MIDIEvent& event : track.notes.Get()) {
			if (event.note == tag && event.IsNoteOn())
				return event.frame;
		}
		return kBlockFrames;
	}

	void Sequencer::Start(TrackRuntime& track, const SoundingNote& note, u8 velocity, u32 at) {
		for (u32 i = 0; i < track.soundingCount; ++i) {
			if (track.sounding[i].pitch != note.pitch)
				continue;
			if (FindStart(track, track.sounding[i].tag) == at) {
				track.sounding[i].off = std::max(track.sounding[i].off, note.off);
				return;
			}
			End(track, i, at);
			break;
		}
		if (track.soundingCount == track.sounding.size() || track.notes.GetSpace() <= track.soundingCount + 1)
			return;
		mNextTag = (mNextTag + 1) & 0x7FFFFFFF;
		SoundingNote& entry = track.sounding[track.soundingCount++];
		entry = note;
		entry.tag = mNextTag;
		track.notes.Add(MIDIEvent::NoteOn(at, note.pitch, velocity, entry.tag));
	}

	void Sequencer::End(TrackRuntime& track, u32 index, u32 at) {
		const SoundingNote& note = track.sounding[index];
		if (const u32 start = FindStart(track, note.tag); start < kBlockFrames)
			at = std::max(at, start + 1);
		track.notes.Add(MIDIEvent::NoteOff(at, note.pitch, note.tag));
		track.sounding[index] = track.sounding[--track.soundingCount];
	}

	void Sequencer::Play(const TrackNode& node, const Stretch& stretch) {
		TrackRuntime& track = *node.runtime;
		const i64 to = stretch.from + stretch.frames;
		auto clip = std::upper_bound(node.lane.begin(), node.lane.end(), stretch.from, [](i64 frame, const LaneClip& entry) { return frame < entry.end; });
		for (; clip != node.lane.end() && clip->start < to; ++clip) {
			const std::vector<ProgramNote>& notes = clip->program->notes;
			auto note = std::lower_bound(notes.begin(), notes.end(), stretch.from, [](const ProgramNote& entry, i64 frame) { return entry.on < frame; });
			for (; note != notes.end() && note->on < std::min(to, clip->end); ++note) {
				for (u32 i = track.soundingCount; i-- > 0;) {
					if (!track.sounding[i].live && track.sounding[i].off <= note->on)
						End(track, i, stretch.at + (u32)std::max<i64>(track.sounding[i].off - stretch.from, 0));
				}
				SoundingNote sounding;
				sounding.pitch = note->pitch;
				sounding.clip = clip->program->id;
				sounding.id = note->id;
				sounding.off = std::min(note->off, clip->end);
				Start(track, sounding, note->velocity, stretch.at + (u32)(note->on - stretch.from));
			}
		}
		for (u32 i = track.soundingCount; i-- > 0;) {
			if (!track.sounding[i].live && track.sounding[i].off < to)
				End(track, i, stretch.at + (u32)std::max<i64>(track.sounding[i].off - stretch.from, 0));
		}
	}

	void Sequencer::Chase(const TrackNode& node, i64 frame, u32 at) {
		for (const LaneClip& clip : node.lane) {
			if (clip.start >= frame || clip.end <= frame)
				continue;
			for (const ProgramNote& note : clip.program->notes) {
				if (note.on >= frame)
					break;
				if (note.off <= frame)
					continue;
				SoundingNote sounding;
				sounding.pitch = note.pitch;
				sounding.clip = clip.program->id;
				sounding.id = note.id;
				sounding.off = std::min(note.off, clip.end);
				Start(*node.runtime, sounding, note.velocity, at);
			}
		}
	}

	void Sequencer::Release(TrackRuntime& track, u32 at) {
		for (u32 i = track.soundingCount; i-- > 0;) {
			if (!track.sounding[i].live)
				End(track, i, at);
		}
	}

	void Sequencer::Reconcile(const TrackNode& node, i64 frame) {
		TrackRuntime& track = *node.runtime;
		for (u32 i = track.soundingCount; i-- > 0;) {
			SoundingNote& sounding = track.sounding[i];
			if (sounding.live)
				continue;
			const ProgramNote* found = nullptr;
			i64 end = 0;
			for (const LaneClip& clip : node.lane) {
				if (clip.program->id != sounding.clip || clip.start > frame || clip.end <= frame)
					continue;
				for (const ProgramNote& note : clip.program->notes) {
					if (note.id == sounding.id && note.pitch == sounding.pitch && note.on <= frame && note.off > frame) {
						found = &note;
						end = std::min(note.off, clip.end);
					}
				}
			}
			if (found)
				sounding.off = end;
			else
				End(track, i, 0);
		}
	}

	void Sequencer::PlayLive(TrackRuntime& track, const MIDIEvent& event) {
		if (event.IsNoteOn()) {
			SoundingNote sounding;
			sounding.pitch = event.data1;
			sounding.live = true;
			Start(track, sounding, event.data2, std::min(event.frame, kBlockFrames - 2));
		} else if (track.notes.GetSpace() > track.soundingCount) {
			track.notes.Add(event);
		}
	}

	void Sequencer::EndLive(TrackRuntime& track, u8 pitch, u32 at) {
		for (u32 i = track.soundingCount; i-- > 0;) {
			if (track.sounding[i].live && track.sounding[i].pitch == pitch)
				End(track, i, at);
		}
	}

	void Sequencer::ReleaseLive(TrackRuntime& track, u32 at) {
		for (u32 i = track.soundingCount; i-- > 0;) {
			if (track.sounding[i].live)
				End(track, i, at);
		}
	}
}
