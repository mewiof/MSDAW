#include "Edit/ClipEdits.h"

#include "Edit/Clone.h"
#include "Edit/Resize.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

namespace daw::edits {
	using clips::kMinLength;
	using ClipSet = std::unordered_set<ClipID>;

	static constexpr f64 kTolerance = 1e-6;

	static void SortClips(std::vector<Ref<Clip>>& clips) {
		std::stable_sort(clips.begin(), clips.end(), [](const Ref<Clip>& a, const Ref<Clip>& b) { return a->start < b->start; });
	}

	static std::vector<TrackID> FindTracks(const Project& project, const ClipSet& ids) {
		std::vector<TrackID> tracks;
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
			if (std::any_of(track.clips.begin(), track.clips.end(), [&](const Ref<Clip>& clip) { return ids.contains(clip->id); }))
				tracks.push_back(track.id);
		});
		return tracks;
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
			const f64 length = clips::GetFileSeconds(*audio, tempo, clip.start, beat);
			audio->length = audio->fileLength > 0.0 ? std::min(length, std::max(audio->fileLength - audio->offset, audio->length)) : length;
			LimitFades(clip, tempo);
			return;
		}
		clip.GetMIDI()->length = beat - clip.start;
	}

	struct Span {
		f64 start;
		f64 end;
	};

	static void Renew(Draft& draft, Clip& clip) {
		const ClipID original = std::exchange(clip.id, ClipID::New());
		draft.AddCopy(original.value, clip.id.value);
	}

	static std::vector<std::shared_ptr<Clip>> MakeParts(Draft& draft, const Clip& clip, const TempoMap& tempo, const std::vector<Span>& spans) {
		std::vector<std::shared_ptr<Clip>> parts;
		for (usize i = 0; i < spans.size(); ++i) {
			auto part = std::make_shared<Clip>(clip);
			if (i > 0)
				Renew(draft, *part);
			if (AudioClip* audio = part->GetAudio()) {
				if (i > 0)
					audio->fadeIn = 0.0;
				if (i + 1 < spans.size())
					audio->fadeOut = 0.0;
			}
			if (spans[i].start > clip.start)
				CropLeft(*part, tempo, spans[i].start);
			if (spans[i].end < clips::GetEnd(*part, tempo))
				CropRight(*part, tempo, spans[i].end);
			parts.push_back(std::move(part));
		}
		return parts;
	}

	static void ResolveOverlaps(Draft& draft, const TempoMap& tempo, TrackID trackID, const ClipSet& winners) {
		const Track& track = *find::TrackByID(draft.Get(), trackID);
		std::vector<Ref<Clip>> clips = track.clips;
		SortClips(clips);

		std::vector<Ref<Clip>> result;
		std::vector<Span> taken;
		for (const Ref<Clip>& clip : clips) {
			if (!winners.contains(clip->id))
				continue;
			if (!taken.empty() && taken.back().end > clip->start + kTolerance) {
				const Span rest = {taken.back().start, clip->start};
				const Ref<Clip> cut = std::move(result.back());
				result.pop_back();
				taken.pop_back();
				if (rest.end - rest.start >= kMinLength) {
					result.push_back(MakeParts(draft, *cut, tempo, {rest}).front());
					taken.push_back(rest);
				}
			}
			result.push_back(clip);
			taken.push_back({clip->start, clips::GetEnd(*clip, tempo)});
		}

		for (const Ref<Clip>& clip : clips) {
			if (winners.contains(clip->id))
				continue;
			const f64 end = clips::GetEnd(*clip, tempo);
			auto next = std::partition_point(taken.begin(), taken.end(), [&](const Span& span) { return span.end <= clip->start + kTolerance; });
			if (next == taken.end() || next->start >= end - kTolerance) {
				result.push_back(clip);
				continue;
			}
			std::vector<Span> rests;
			f64 start = clip->start;
			for (; next != taken.end() && next->start < end - kTolerance; ++next) {
				if (next->start - start >= kMinLength)
					rests.push_back({start, next->start});
				start = next->end;
			}
			if (end - start >= kMinLength)
				rests.push_back({start, end});
			for (std::shared_ptr<Clip>& part : MakeParts(draft, *clip, tempo, rests))
				result.push_back(std::move(part));
		}
		SortClips(result);
		if (result != track.clips)
			draft.EditTrack(trackID)->clips = std::move(result);
	}

	static f64 LimitLeftEdge(const Clip& clip, const TempoMap& tempo, f64 beats, f64 step, f64 earliest) {
		const AudioClip* audio = clip.GetAudio();
		const f64 content = audio ? clips::GetBeatAfter(*audio, tempo, clip.start, -audio->offset) : clip.start - clip.GetMIDI()->offset;
		return std::max(clip.start - LimitResize(clips::GetLength(clip, tempo), -beats, step, kMinLength), std::min(std::max(content, earliest), clip.start));
	}

	static f64 LimitRightEdge(const Clip& clip, const TempoMap& tempo, f64 beats, f64 step, f64 latest) {
		const f64 end = clips::GetEnd(clip, tempo);
		if (const AudioClip* audio = clip.GetAudio(); audio && audio->fileLength > 0.0)
			latest = std::min(latest, clips::GetBeatAfter(*audio, tempo, clip.start, audio->fileLength - audio->offset));
		return std::min(end + LimitResize(end - clip.start, beats, step, kMinLength), std::max(latest, end));
	}

	void ResizeClips(Draft& draft, const TempoMap& tempo, const ClipIDs& ids, bool left, f64 beats, f64 step) {
		const ClipSet chosen(ids.begin(), ids.end());
		for (const TrackID track : FindTracks(draft.Get(), chosen)) {
			const std::vector<Ref<Clip>>& clips = find::TrackByID(draft.Get(), track)->clips;
			std::vector<std::pair<usize, f64>> edges;
			// chosen clips don't cut each other
			f64 limit = left ? 0.0 : INFINITY;
			for (usize i = 0; i < clips.size(); ++i) {
				const usize index = left ? i : clips.size() - 1 - i;
				const Clip& clip = *clips[index];
				if (!chosen.contains(clip.id))
					continue;
				const f64 end = clips::GetEnd(clip, tempo);
				const f64 beat = left ? LimitLeftEdge(clip, tempo, beats, step, limit) : LimitRightEdge(clip, tempo, beats, step, limit);
				if (std::abs(beat - (left ? clip.start : end)) > kTolerance)
					edges.emplace_back(index, beat);
				limit = left ? end : clip.start;
			}
			if (edges.empty())
				continue;
			std::vector<Ref<Clip>>& edited = draft.EditTrack(track)->clips;
			for (const auto& [index, beat] : edges)
				(left ? CropLeft : CropRight)(Draft::Own(edited[index]), tempo, beat);
			ResolveOverlaps(draft, tempo, track, chosen);
		}
	}

	void ResizeClipLeft(Draft& draft, ClipID id, f64 beat, f64 step) {
		if (const ClipPlace place = find::ClipByID(draft.Get(), id))
			ResizeClips(draft, MakeTempoMap(draft.Get()), {id}, true, beat - place.clip->start, step);
	}

	void ResizeClipRight(Draft& draft, ClipID id, f64 beat, f64 step) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		if (const ClipPlace place = find::ClipByID(draft.Get(), id))
			ResizeClips(draft, tempo, {id}, false, beat - clips::GetEnd(*place.clip, tempo), step);
	}

	struct Landing {
		TrackID track;
		std::shared_ptr<Clip> clip;
	};

	static ClipIDs Land(Draft& draft, const TempoMap& tempo, const std::vector<Landing>& landings) {
		ClipIDs ids;
		std::unordered_set<TrackID> tracks;
		for (const Landing& landing : landings) {
			draft.EditTrack(landing.track)->clips.push_back(landing.clip);
			ids.push_back(landing.clip->id);
			tracks.insert(landing.track);
		}
		const ClipSet landed(ids.begin(), ids.end());
		for (const TrackID track : tracks)
			ResolveOverlaps(draft, tempo, track, landed);
		return ids;
	}

	static ClipID PlaceClip(Draft& draft, TrackID trackID, const std::shared_ptr<Clip>& clip) {
		const Track* track = find::TrackByID(draft.Get(), trackID);
		if (!track || !AcceptsClips(*track))
			return {};
		clip->id = ClipID::New();
		clip->start = std::max(clip->start, 0.0);
		return Land(draft, MakeTempoMap(draft.Get()), {{trackID, clip}}).front();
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
		const ClipSet chosen(ids.begin(), ids.end());
		for (const TrackID track : FindTracks(draft.Get(), chosen))
			std::erase_if(draft.EditTrack(track)->clips, [&](const Ref<Clip>& clip) { return chosen.contains(clip->id); });
	}

	void MoveClips(Draft& draft, const std::vector<ClipMove>& moves) {
		std::unordered_map<ClipID, ClipMove> wanted;
		for (const ClipMove& move : moves) {
			const Track* target = find::TrackByID(draft.Get(), move.track);
			if (target && AcceptsClips(*target))
				wanted[move.id] = move;
		}
		ClipIDs ids;
		std::vector<Landing> landings;
		find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips) {
				const auto move = wanted.find(clip->id);
				if (move == wanted.end())
					continue;
				auto moved = std::make_shared<Clip>(*clip);
				moved->start = std::max(move->second.start, 0.0);
				ids.push_back(clip->id);
				landings.push_back({move->second.track, std::move(moved)});
			}
		});
		DeleteClips(draft, ids);
		Land(draft, MakeTempoMap(draft.Get()), landings);
	}

	ClipIDs SplitClips(Draft& draft, const ClipIDs& ids, f64 beat) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		ClipIDs halves;
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(draft.Get(), id);
			if (!place)
				continue;
			const Span whole = {place.clip->start, clips::GetEnd(*place.clip, tempo)};
			if (beat <= whole.start + kMinLength || beat >= whole.end - kMinLength)
				continue;
			const std::vector<std::shared_ptr<Clip>> parts = MakeParts(draft, *place.clip, tempo, {{whole.start, beat}, {beat, whole.end}});
			std::vector<Ref<Clip>>& all = draft.EditTrack(place.track->id)->clips;
			*std::find_if(all.begin(), all.end(), [&](const Ref<Clip>& clip) { return clip->id == id; }) = parts[0];
			all.push_back(parts[1]);
			SortClips(all);
			halves.push_back(parts[1]->id);
		}
		return halves;
	}

	ClipIDs DuplicateClips(Draft& draft, const ClipIDs& ids) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		f64 first = INFINITY;
		f64 last = 0.0;
		std::vector<Landing> landings;
		for (const ClipID id : ids) {
			const ClipPlace place = find::ClipByID(draft.Get(), id);
			if (!place)
				continue;
			first = std::min(first, place.clip->start);
			last = std::max(last, clips::GetEnd(*place.clip, tempo));
			landings.push_back({place.track->id, std::make_shared<Clip>(*place.clip)});
		}
		for (const Landing& landing : landings) {
			Renew(draft, *landing.clip);
			landing.clip->start += last - first;
		}
		return Land(draft, tempo, landings);
	}

	std::vector<TrackID> GetLanes(const Project& project) {
		std::vector<TrackID> lanes;
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) { lanes.push_back(track.id); });
		return lanes;
	}

	ClipClipboard CopyClips(const Project& project, const ClipIDs& ids) {
		const ClipSet chosen(ids.begin(), ids.end());
		ClipClipboard clipboard;
		std::unordered_set<SequenceID> sequences;
		u32 lane = 0;
		f64 first = INFINITY;
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips) {
				if (!chosen.contains(clip->id))
					continue;
				clipboard.items.push_back({clip, lane, clip->start});
				first = std::min(first, clip->start);
				if (const MIDIClip* midi = clip->GetMIDI())
					sequences.insert(midi->sequence);
			}
			++lane;
		});
		const u32 top = clipboard.items.empty() ? 0 : clipboard.items.front().lane;
		for (ClipClipboard::Item& item : clipboard.items) {
			item.lane -= top;
			item.beat -= first;
		}
		std::copy_if(project.sequences.begin(), project.sequences.end(), std::back_inserter(clipboard.sequences), [&](const Ref<Sequence>& sequence) { return sequences.contains(sequence->id); });
		return clipboard;
	}

	ClipIDs PasteClips(Draft& draft, const ClipClipboard& clipboard, TrackID track, f64 beat) {
		const std::vector<TrackID> lanes = GetLanes(draft.Get());
		const usize top = (usize)(std::find(lanes.begin(), lanes.end(), track) - lanes.begin());
		std::unordered_map<u32, TrackID> targets;
		usize next = top;
		for (const ClipClipboard::Item& item : clipboard.items) {
			if (targets.contains(item.lane))
				continue;
			next = std::max(next, top + item.lane);
			while (next < lanes.size() && !AcceptsClips(*find::TrackByID(draft.Get(), lanes[next])))
				++next;
			if (next >= lanes.size())
				break;
			targets[item.lane] = lanes[next++];
		}
		std::vector<const ClipClipboard::Item*> items;
		std::vector<Ref<Clip>> originals;
		for (const ClipClipboard::Item& item : clipboard.items) {
			if (targets.contains(item.lane)) {
				items.push_back(&item);
				originals.push_back(item.clip);
			}
		}
		const ClipCopies copies = CloneClips(draft, originals, clipboard.sequences);
		AddSequences(draft, copies.sequences);
		std::vector<Landing> landings;
		for (usize i = 0; i < items.size(); ++i) {
			auto clip = std::make_shared<Clip>(*copies.clips[i]);
			clip->start = std::max(beat, 0.0) + items[i]->beat;
			landings.push_back({targets[items[i]->lane], std::move(clip)});
		}
		return Land(draft, MakeTempoMap(draft.Get()), landings);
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

	void KeepInRange(AudioClip& audio) {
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
		const ClipSet chosen(ids.begin(), ids.end());
		for (const TrackID track : FindTracks(draft.Get(), chosen)) {
			ClipSet edited;
			bool grown = false;
			for (Ref<Clip>& entry : draft.EditTrack(track)->clips) {
				if (!chosen.contains(entry->id) || !entry->GetAudio())
					continue;
				Clip& clip = Draft::Own(entry);
				const f64 end = clips::GetEnd(clip, tempo);
				edit(*clip.GetAudio(), clip);
				KeepInRange(*clip.GetAudio());
				LimitFades(clip, tempo);
				grown |= clips::GetEnd(clip, tempo) > end;
				edited.insert(clip.id);
			}
			if (grown)
				ResolveOverlaps(draft, tempo, track, edited);
		}
	}

	void SetWarpEnabled(Draft& draft, const ClipIDs& ids, bool enabled) {
		const TempoMap tempo = MakeTempoMap(draft.Get());
		EditAudioClips(draft, ids, [&](AudioClip& audio, const Clip& clip) {
			if (enabled && !audio.warp.enabled)
				audio.warp.bpm = tempo.GetBPM(clip.start);
			audio.warp.enabled = enabled;
		});
	}

	void SetFileLengths(Draft& draft, const FileLengths& seconds) {
		ClipSet changed;
		find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips) {
				const AudioClip* audio = clip->GetAudio();
				const auto file = audio ? seconds.find(audio->path) : seconds.end();
				if (file != seconds.end() && file->second != audio->fileLength)
					changed.insert(clip->id);
			}
		});
		for (const TrackID track : FindTracks(draft.Get(), changed)) {
			for (Ref<Clip>& clip : draft.EditTrack(track)->clips) {
				if (changed.contains(clip->id)) {
					AudioClip& audio = *Draft::Own(clip).GetAudio();
					audio.fileLength = seconds.at(audio.path);
				}
			}
		}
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
