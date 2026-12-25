#include "Edit/ClipEdits.h"

#include "Edit/Clone.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace daw::edits {
	using clips::kMinLength;

	static bool Contains(const ClipIDs& ids, ClipID id) {
		return std::find(ids.begin(), ids.end(), id) != ids.end();
	}

	static void SortClips(std::vector<Ref<Clip>>& clips) {
		std::stable_sort(clips.begin(), clips.end(), [](const Ref<Clip>& a, const Ref<Clip>& b) { return a->start < b->start; });
	}

	bool AcceptsClips(const Track& track) {
		return track.kind == TrackKind::Track;
	}

	static void LimitFades(Clip& clip, const TempoMap& tempo) {
		if (AudioClip* audio = clip.GetAudio()) {
			const f64 length = clips::GetLength(clip, tempo);
			audio->fadeIn = std::clamp(audio->fadeIn, 0.0, length);
			audio->fadeOut = std::clamp(audio->fadeOut, 0.0, length - audio->fadeIn);
		}
	}

	static void CropLeft(Clip& clip, const TempoMap& tempo, f64 beat) {
		if (AudioClip* audio = clip.GetAudio()) {
			const f64 end = clips::GetEnd(clip, tempo);
			audio->offset = std::max(audio->offset + clips::GetFileSeconds(*audio, tempo, clip.start, beat), 0.0);
			audio->length = clips::GetFileSeconds(*audio, tempo, beat, end);
			clip.start = beat;
			LimitFades(clip, tempo);
			return;
		}
		MIDIClip& midi = *clip.GetMIDI();
		midi.offset += beat - clip.start;
		midi.length -= beat - clip.start;
		clip.start = beat;
	}

	static void CropRight(Clip& clip, const TempoMap& tempo, f64 beat) {
		if (AudioClip* audio = clip.GetAudio()) {
			audio->length = clips::GetFileSeconds(*audio, tempo, clip.start, beat);
			if (audio->fileLength > 0.0)
				audio->length = std::min(audio->length, std::max(audio->fileLength - audio->offset, 0.0));
			LimitFades(clip, tempo);
			return;
		}
		clip.GetMIDI()->length = beat - clip.start;
	}

	f64 ClampLeftEdge(const Clip& clip, const TempoMap& tempo, f64 beat, f64 minLength) {
		const f64 end = clips::GetEnd(clip, tempo);
		f64 first = clip.start;
		if (const AudioClip* audio = clip.GetAudio()) {
			first = clips::GetBeatAfter(*audio, tempo, clip.start, -audio->offset);
		} else {
			first = clip.start - clip.GetMIDI()->offset;
		}
		return std::max({std::min(beat, end - std::max(minLength, kMinLength)), first, 0.0});
	}

	f64 ClampRightEdge(const Clip& clip, const TempoMap& tempo, f64 beat, f64 minLength) {
		beat = std::max(beat, clip.start + std::max(minLength, kMinLength));
		const AudioClip* audio = clip.GetAudio();
		if (audio && audio->fileLength > 0.0)
			beat = std::min(beat, std::max(clips::GetBeatAfter(*audio, tempo, clip.start, audio->fileLength - audio->offset), clip.start + kMinLength));
		return beat;
	}

	void ResizeClipLeft(Draft& draft, ClipID id, f64 beat, f64 minLength) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		const ClipPlace place = find::ClipByID(draft.Get(), id);
		if (!place)
			return;
		const TrackID track = place.track->id;
		beat = ClampLeftEdge(*place.clip, tempo, beat, minLength);
		if (beat == place.clip->start)
			return;
		CropLeft(*draft.EditClip(id), tempo, beat);
		SortClips(draft.EditTrack(track)->clips);
		ResolveOverlaps(draft, track, {id});
	}

	void ResizeClipRight(Draft& draft, ClipID id, f64 beat, f64 minLength) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		const ClipPlace place = find::ClipByID(draft.Get(), id);
		if (!place)
			return;
		const TrackID track = place.track->id;
		beat = ClampRightEdge(*place.clip, tempo, beat, minLength);
		if (beat == clips::GetEnd(*place.clip, tempo))
			return;
		CropRight(*draft.EditClip(id), tempo, beat);
		ResolveOverlaps(draft, track, {id});
	}

	static std::shared_ptr<Clip> CutAt(Clip& clip, const TempoMap& tempo, f64 beat) {
		auto right = std::make_shared<Clip>(clip);
		right->id = ClipID::New();
		CropLeft(*right, tempo, beat);
		CropRight(clip, tempo, beat);
		if (AudioClip* audio = right->GetAudio()) {
			audio->fadeIn = 0.0;
			LimitFades(*right, tempo);
			clip.GetAudio()->fadeOut = 0.0;
		}
		return right;
	}

	void ResolveOverlaps(Draft& draft, TrackID trackID, const ClipIDs& winners) {
		constexpr f64 kTolerance = 1e-6;
		const TempoMap tempo = MakeTempoMap(draft.Get());
		const Track* current = find::TrackByID(draft.Get(), trackID);
		if (!current)
			return;
		struct Span {
			f64 start;
			f64 end;
		};
		std::vector<Span> taken;
		for (const Ref<Clip>& clip : current->clips) {
			if (Contains(winners, clip->id))
				taken.push_back({clip->start, clips::GetEnd(*clip, tempo)});
		}

		std::vector<Ref<Clip>> remaining;
		bool changed = false;
		for (const Ref<Clip>& clip : current->clips) {
			if (Contains(winners, clip->id)) {
				remaining.push_back(clip);
				continue;
			}
			std::vector<Ref<Clip>> pieces = {clip};
			for (const Span& span : taken) {
				std::vector<Ref<Clip>> next;
				for (Ref<Clip>& piece : pieces) {
					const f64 start = piece->start;
					const f64 end = clips::GetEnd(*piece, tempo);
					if (span.end <= start + kTolerance || span.start >= end - kTolerance) {
						next.push_back(piece);
						continue;
					}
					changed = true;
					if (end - span.end >= kMinLength) {
						auto right = std::make_shared<Clip>(*piece);
						if (span.start - start >= kMinLength)
							right->id = ClipID::New();
						CropLeft(*right, tempo, span.end);
						next.push_back(right);
					}
					if (span.start - start >= kMinLength) {
						auto left = std::make_shared<Clip>(*piece);
						CropRight(*left, tempo, span.start);
						next.push_back(left);
					}
				}
				pieces = std::move(next);
			}
			remaining.insert(remaining.end(), pieces.begin(), pieces.end());
		}
		if (!changed)
			return;
		SortClips(remaining);
		draft.EditTrack(trackID)->clips = std::move(remaining);
	}

	static ClipID PlaceClip(Draft& draft, TrackID trackID, const std::shared_ptr<Clip>& clip) {
		Track* track = draft.EditTrack(trackID);
		if (!track || !AcceptsClips(*track))
			return {};
		clip->id = ClipID::New();
		clip->start = std::max(clip->start, 0.0);
		track->clips.push_back(clip);
		SortClips(track->clips);
		ResolveOverlaps(draft, trackID, {clip->id});
		return clip->id;
	}

	ClipID AddMIDIClip(Draft& draft, TrackID track, f64 start, f64 length, std::string name, std::vector<Note> notes) {
		auto sequence = std::make_shared<Sequence>();
		sequence->id = SequenceID::New();
		sequence->notes = std::move(notes);
		clips::SortNotes(sequence->notes);
		for (Note& note : sequence->notes)
			note.id = NoteID::New();
		auto clip = std::make_shared<Clip>();
		clip->name = std::move(name);
		clip->start = start;
		clip->content = MIDIClip{sequence->id, std::max(length, kMinLength), 0.0};
		const ClipID id = PlaceClip(draft, track, clip);
		if (id)
			AddSequences(draft, {sequence});
		return id;
	}

	ClipID AddAudioClip(Draft& draft, TrackID track, f64 start, AudioClip audio, std::string name) {
		auto clip = std::make_shared<Clip>();
		clip->name = std::move(name);
		clip->start = start;
		clip->content = std::move(audio);
		return PlaceClip(draft, track, clip);
	}

	void DeleteClips(Draft& draft, const ClipIDs& ids) {
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(draft.Get(), id);
			if (place)
				std::erase_if(draft.EditTrack(place.track->id)->clips, [&](const Ref<Clip>& clip) { return clip->id == id; });
		}
	}

	void MoveClips(Draft& draft, const std::vector<ClipMove>& moves) {
		std::unordered_map<TrackID, ClipIDs> landed;
		for (const ClipMove& move : moves) {
			const ClipPlace place = find::ClipByID(draft.Get(), move.id);
			const Track* target = find::TrackByID(draft.Get(), move.track);
			if (!place || !target || !AcceptsClips(*target))
				continue;
			const TrackID source = place.track->id;
			draft.EditClip(move.id)->start = std::max(move.start, 0.0);
			std::vector<Ref<Clip>>& from = draft.EditTrack(source)->clips;
			const auto found = std::find_if(from.begin(), from.end(), [&](const Ref<Clip>& clip) { return clip->id == move.id; });
			const Ref<Clip> clip = *found;
			from.erase(found);
			draft.EditTrack(move.track)->clips.push_back(clip);
			landed[move.track].push_back(move.id);
		}
		for (const auto& [track, ids] : landed) {
			SortClips(draft.EditTrack(track)->clips);
			ResolveOverlaps(draft, track, ids);
		}
	}

	ClipIDs SplitClips(Draft& draft, const ClipIDs& ids, f64 beat) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		ClipIDs halves;
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(draft.Get(), id);
			if (!place || beat <= place.clip->start + kMinLength || beat >= clips::GetEnd(*place.clip, tempo) - kMinLength)
				continue;
			const TrackID track = place.track->id;
			const std::shared_ptr<Clip> right = CutAt(*draft.EditClip(id), tempo, beat);
			halves.push_back(right->id);
			std::vector<Ref<Clip>>& all = draft.EditTrack(track)->clips;
			all.push_back(right);
			SortClips(all);
		}
		return halves;
	}

	ClipIDs DuplicateClips(Draft& draft, const ClipIDs& ids) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		f64 first = INFINITY;
		f64 last = 0.0;
		for (const ClipID id : ids) {
			if (const ClipPlace place = find::ClipByID(draft.Get(), id)) {
				first = std::min(first, place.clip->start);
				last = std::max(last, clips::GetEnd(*place.clip, tempo));
			}
		}
		ClipIDs copies;
		std::unordered_map<TrackID, ClipIDs> landed;
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(draft.Get(), id);
			if (!place)
				continue;
			const TrackID track = place.track->id;
			auto copy = std::make_shared<Clip>(*place.clip);
			copy->id = ClipID::New();
			copy->start += last - first;
			copies.push_back(copy->id);
			landed[track].push_back(copy->id);
			draft.EditTrack(track)->clips.push_back(copy);
		}
		for (const auto& [track, winners] : landed) {
			SortClips(draft.EditTrack(track)->clips);
			ResolveOverlaps(draft, track, winners);
		}
		return copies;
	}

	std::vector<TrackID> GetLanes(const Project& project) {
		std::vector<TrackID> lanes;
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) { lanes.push_back(track.id); });
		return lanes;
	}

	ClipClipboard CopyClips(const Project& project, const ClipIDs& ids) {
		ClipClipboard clipboard;
		u32 lane = 0;
		f64 first = INFINITY;
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips) {
				if (!Contains(ids, clip->id))
					continue;
				clipboard.items.push_back({clip, lane, clip->start});
				first = std::min(first, clip->start);
				const MIDIClip* midi = clip->GetMIDI();
				const auto held = [&](const Ref<Sequence>& sequence) { return sequence->id == midi->sequence; };
				if (midi && std::none_of(clipboard.sequences.begin(), clipboard.sequences.end(), held)) {
					const auto found = std::find_if(project.sequences.begin(), project.sequences.end(), held);
					if (found != project.sequences.end())
						clipboard.sequences.push_back(*found);
				}
			}
			++lane;
		});
		const u32 top = clipboard.items.empty() ? 0 : clipboard.items.front().lane;
		for (ClipClipboard::Item& item : clipboard.items) {
			item.lane -= top;
			item.beat -= first;
		}
		return clipboard;
	}

	ClipIDs PasteClips(Draft& draft, const ClipClipboard& clipboard, TrackID track, f64 beat) {
		const std::vector<TrackID> lanes = GetLanes(draft.Get());
		const usize top = (usize)(std::find(lanes.begin(), lanes.end(), track) - lanes.begin());
		std::vector<Ref<Clip>> landing;
		std::vector<std::pair<TrackID, f64>> places;
		for (const ClipClipboard::Item& item : clipboard.items) {
			if (top + item.lane >= lanes.size() || !AcceptsClips(*find::TrackByID(draft.Get(), lanes[top + item.lane])))
				continue;
			landing.push_back(item.clip);
			places.push_back({lanes[top + item.lane], std::max(beat, 0.0) + item.beat});
		}
		const ClipCopies copies = CloneClips(draft, landing, clipboard.sequences);
		AddSequences(draft, copies.sequences);
		ClipIDs pasted;
		std::unordered_map<TrackID, ClipIDs> landed;
		for (usize i = 0; i < copies.clips.size(); ++i) {
			auto clip = std::make_shared<Clip>(*copies.clips[i]);
			clip->start = places[i].second;
			draft.EditTrack(places[i].first)->clips.push_back(clip);
			landed[places[i].first].push_back(clip->id);
			pasted.push_back(clip->id);
		}
		for (const auto& [lane, winners] : landed) {
			SortClips(draft.EditTrack(lane)->clips);
			ResolveOverlaps(draft, lane, winners);
		}
		return pasted;
	}

	void SetClipNames(Draft& draft, const ClipIDs& ids, const std::string& name) {
		for (const ClipID id : ids) {
			if (Clip* clip = draft.EditClip(id))
				clip->name = name;
		}
	}

	void SetClipsEnabled(Draft& draft, const ClipIDs& ids, bool enabled) {
		for (const ClipID id : ids) {
			if (Clip* clip = draft.EditClip(id))
				clip->enabled = enabled;
		}
	}

	static void KeepInRange(AudioClip& audio) {
		audio.warp.bpm = std::clamp(audio.warp.bpm, 20.0, 999.0);
		audio.warp.envelope = std::clamp(audio.warp.envelope, 0.0f, 1.0f);
		audio.warp.grainMs = std::clamp(audio.warp.grainMs, 20.0f, 300.0f);
		audio.warp.fluctuation = std::clamp(audio.warp.fluctuation, 0.0f, 1.0f);
		audio.warp.formants = std::clamp(audio.warp.formants, 0.0f, 1.0f);
		audio.semitones = std::clamp(audio.semitones, -48.0, 48.0);
		audio.cents = std::clamp(audio.cents, -100.0, 100.0);
		audio.gainDb = std::clamp(audio.gainDb, -60.0f, 24.0f);
	}

	void EditAudioClips(Draft& draft, const ClipIDs& ids, const std::function<void(AudioClip&, const Clip&)>& edit) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		std::unordered_map<TrackID, ClipIDs> grown;
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(draft.Get(), id);
			if (!place || !place.clip->GetAudio())
				continue;
			const f64 before = clips::GetEnd(*place.clip, tempo);
			const TrackID track = place.track->id;
			Clip& clip = *draft.EditClip(id);
			edit(*clip.GetAudio(), clip);
			KeepInRange(*clip.GetAudio());
			LimitFades(clip, tempo);
			if (clips::GetEnd(clip, tempo) > before)
				grown[track].push_back(id);
		}
		for (const auto& [track, winners] : grown)
			ResolveOverlaps(draft, track, winners);
	}

	void SetWarpEnabled(Draft& draft, const ClipIDs& ids, bool enabled) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		EditAudioClips(draft, ids, [&](AudioClip& audio, const Clip& clip) {
			if (enabled && !audio.warp.enabled)
				audio.warp.bpm = tempo.GetBPM(clip.start);
			audio.warp.enabled = enabled;
		});
	}

	void ReverseClips(Draft& draft, const ClipIDs& ids) {
		EditAudioClips(draft, ids, [](AudioClip& audio, const Clip&) {
			if (audio.fileLength > 0.0)
				audio.offset = std::max(audio.fileLength - audio.offset - audio.length, 0.0);
			audio.reversed = !audio.reversed;
		});
	}

	void MakeClipsUnique(Draft& draft, const ClipIDs& ids) {
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(draft.Get(), id);
			const MIDIClip* midi = place ? place.clip->GetMIDI() : nullptr;
			if (!midi || find::CountSequenceUsers(draft.Get(), midi->sequence) < 2)
				continue;
			auto sequence = std::make_shared<Sequence>(*find::SequenceByID(draft.Get(), midi->sequence));
			sequence->id = SequenceID::New();
			for (Note& note : sequence->notes)
				note.id = NoteID::New();
			draft.EditClip(id)->GetMIDI()->sequence = sequence->id;
			AddSequences(draft, {sequence});
		}
	}

	f64 GetContentEnd(const Project& project) {
		const TempoMap tempo = MakeTempoMap(project);
		f64 end = 0.0;
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips)
				end = std::max(end, clips::GetEnd(*clip, tempo));
		});
		return end;
	}
}
