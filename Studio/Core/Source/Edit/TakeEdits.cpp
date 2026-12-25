#include "Edit/TakeEdits.h"

#include "Edit/ClipEdits.h"
#include "Edit/NoteEdits.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <unordered_map>

namespace daw::edits {
	using curves::kBeatEpsilon;

	static bool HidesNotes(const Project& project, const MIDIClip& midi) {
		const Sequence* sequence = find::SequenceByID(project, midi.sequence);
		return sequence && !sequence->notes.empty() && sequence->notes.back().start > midi.offset + midi.length - kBeatEpsilon;
	}

	static ClipID MakeRoom(Draft& draft, const TempoMap& tempo, TrackID trackID, const Note& note, f64 from, const std::function<bool(const Ref<Clip>&)>& stays) {
		const Track& track = *find::TrackByID(draft.Get(), trackID);
		const auto middle = std::partition_point(track.clips.begin(), track.clips.end(), [&](const Ref<Clip>& clip) { return clip->start <= note.start + kShortestTaken; });
		const auto next = std::find_if(middle, track.clips.end(), stays);
		const auto last = std::find_if(std::make_reverse_iterator(middle), track.clips.rend(), stays);
		const f64 end = last != track.clips.rend() ? clips::GetEnd(**last, tempo) : 0.0;

		const f64 bar = draft.Get().signature.GetBeatsPerBar();
		// a key released a bit late doesn't need the next bar
		const f64 needed = note.GetEnd() - kShortestTaken;
		const f64 wanted = std::min((std::floor(needed / bar + kBeatEpsilon) + 1.0) * bar, next != track.clips.end() ? (*next)->start : INFINITY);
		if (const MIDIClip* midi = last != track.clips.rend() ? (*last)->GetMIDI() : nullptr) {
			const ClipID id = (*last)->id;
			const bool grows = from < end - kBeatEpsilon && !HidesNotes(draft.Get(), *midi);
			if (grows && needed > end - kBeatEpsilon)
				ResizeClipRight(draft, id, wanted, clips::kMinLength);
			if (grows || note.start < end - kBeatEpsilon)
				return id;
		}
		const f64 start = std::max(std::floor(from / bar + kBeatEpsilon) * bar, end);
		return AddMIDIClip(draft, trackID, start, wanted - start, track.name);
	}

	ClipID InsertTake(Draft& draft, TrackID trackID, const std::vector<Note>& notes, f64 from) {
		const Track* track = find::TrackByID(draft.Get(), trackID);
		if (notes.empty() || !track || !AcceptsClips(*track))
			return {};
		const TempoMap tempo = MakeTempoMap(draft.Get());
		std::vector<f64> starts;
		for (const Note& note : notes)
			starts.push_back(note.start);
		std::sort(starts.begin(), starts.end());
		// audio under a note makes room for a new clip
		const auto stays = [&](const Ref<Clip>& clip) {
			const auto played = std::lower_bound(starts.begin(), starts.end(), clip->start - kShortestTaken);
			return clip->GetMIDI() || played == starts.end() || *played >= clips::GetEnd(*clip, tempo);
		};

		ClipID first;
		std::unordered_map<ClipID, std::vector<Note>> parts;
		for (const Note& note : notes) {
			const ClipID id = MakeRoom(draft, tempo, trackID, note, std::min(from, note.start), stays);
			first = first ? first : id;
			parts[id].push_back(note);
		}
		for (auto& [id, part] : parts) {
			const Clip& clip = *find::ClipByID(draft.Get(), id).clip;
			for (Note& note : part) {
				const f64 end = note.GetEnd();
				note.start = std::max(note.start, clip.start);
				note.duration = std::max(end - note.start, kShortestTaken);
			}
			PasteNotes(draft, clip.GetMIDI()->sequence, part, clip.GetMIDI()->offset - clip.start);
		}
		return first;
	}
}
