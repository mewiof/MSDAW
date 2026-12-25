#pragma once

#include "Edit/Draft.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace daw::edits {
	using ClipIDs = std::vector<ClipID>;

	bool AcceptsClips(const Track& track);

	ClipID AddMIDIClip(Draft& draft, TrackID track, f64 start, f64 length, std::string name, std::vector<Note> notes = {});
	ClipID AddAudioClip(Draft& draft, TrackID track, f64 start, AudioClip audio, std::string name);

	void DeleteClips(Draft& draft, const ClipIDs& ids);

	struct ClipMove {
		ClipID id;
		TrackID track;
		f64 start = 0.0;
	};
	void MoveClips(Draft& draft, const std::vector<ClipMove>& moves);

	void ResizeClips(Draft& draft, const TempoMap& tempo, const ClipIDs& ids, bool left, f64 beats, f64 step);
	void ResizeClipLeft(Draft& draft, ClipID id, f64 beat, f64 step);
	void ResizeClipRight(Draft& draft, ClipID id, f64 beat, f64 step);

	ClipIDs SplitClips(Draft& draft, const ClipIDs& ids, f64 beat);

	ClipIDs DuplicateClips(Draft& draft, const ClipIDs& ids);

	struct ClipClipboard {
		struct Item {
			Ref<Clip> clip;
			u32 lane = 0;
			f64 beat = 0.0;
		};
		std::vector<Item> items;
		std::vector<Ref<Sequence>> sequences;
	};
	ClipClipboard CopyClips(const Project& project, const ClipIDs& ids);
	ClipIDs PasteClips(Draft& draft, const ClipClipboard& clipboard, TrackID track, f64 beat);

	void SetClipNames(Draft& draft, const ClipIDs& ids, const std::string& name);
	void SetClipsEnabled(Draft& draft, const ClipIDs& ids, bool enabled);
	void ReverseClips(Draft& draft, const ClipIDs& ids);
	void MakeClipsUnique(Draft& draft, const ClipIDs& ids);

	void KeepInRange(AudioClip& audio);
	void EditAudioClips(Draft& draft, const ClipIDs& ids, const std::function<void(AudioClip&, const Clip&)>& edit);
	void SetWarpEnabled(Draft& draft, const ClipIDs& ids, bool enabled);

	using FileLengths = std::unordered_map<std::string, f64>;
	void SetFileLengths(Draft& draft, const FileLengths& seconds);

	std::vector<TrackID> GetLanes(const Project& project);
	f64 GetContentEnd(const Project& project);
}
