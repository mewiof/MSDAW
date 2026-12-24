#pragma once

#include "Devices/DeviceTypes.h"
#include "Edit/ClipEdits.h"
#include "Edit/CurveEdits.h"
#include "Edit/DeviceEdits.h"
#include "Edit/Draft.h"
#include "Edit/TrackEdits.h"
#include "Model/Project.h"

#include <format>
#include <string>
#include <vector>

namespace daw::test {
	struct Song {
		Ref<Project> project = MakeProject();

		template <typename Edit>
		auto Apply(Edit&& edit) {
			Draft draft(project);
			if constexpr (std::is_void_v<decltype(edit(draft))>) {
				edit(draft);
				project = draft.Finish();
			} else {
				auto result = edit(draft);
				project = draft.Finish();
				return result;
			}
		}

		TrackID AddTrack(std::string name = {}) {
			return Apply([&](Draft& draft) { return edits::AddTrack(draft, {}, std::move(name)); });
		}

		ClipID AddMIDI(TrackID track, f64 start, f64 length, std::vector<Note> notes = {}) {
			return Apply([&](Draft& draft) { return edits::AddMIDIClip(draft, track, start, length, "Clip", std::move(notes)); });
		}

		ClipID AddAudio(TrackID track, f64 start, f64 offset, f64 length, f64 fileLength = 10.0) {
			AudioClip audio;
			audio.path = "C:/test.wav";
			audio.offset = offset;
			audio.length = length;
			audio.fileLength = fileLength;
			return Apply([&](Draft& draft) { return edits::AddAudioClip(draft, track, start, audio, "Audio"); });
		}

		DeviceID AddDevice(OwnerID host, std::string_view type) {
			const Ref<Device> device = MakeDevice(type);
			Apply([&](Draft& draft) { edits::InsertDevice(draft, host, 1000, device); });
			return device->id;
		}

		const Track& GetTrack(TrackID id) const { return *find::TrackByID(*project, id); }
		const Clip& GetClip(ClipID id) const { return *find::ClipByID(*project, id).clip; }
		const Device& GetDevice(DeviceID id) const { return *find::DeviceByID(*project, id).device; }
		TempoMap GetTempo() const { return MakeTempoMap(*project); }
		f64 GetEnd(ClipID id) const { return clips::GetEnd(GetClip(id), GetTempo()); }
	};

	inline Note MakeNote(f64 start, f64 duration = 1.0, u8 pitch = 60, u8 velocity = 100) {
		return {{}, start, duration, pitch, velocity};
	}

	inline CurvePoint MakePoint(f64 beat, f64 value, f32 tension = 0.0f) {
		return {PointID::New(), beat, value, tension};
	}

	inline std::string Describe(const Song& song, TrackID track) {
		std::string text;
		for (const Ref<Clip>& clip : song.GetTrack(track).clips)
			text += (text.empty() ? "" : " ") + std::format("{:g}-{:g}", clip->start, song.GetEnd(clip->id));
		return text;
	}

	inline std::string Describe(const std::vector<Ref<Track>>& tracks) {
		std::string text;
		for (const Ref<Track>& track : tracks) {
			text += (text.empty() ? "" : " ") + track->name;
			if (track->IsGroup())
				text += "(" + Describe(track->children) + ")";
		}
		return text;
	}
}
