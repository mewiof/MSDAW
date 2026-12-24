#include "Session/FileImport.h"

#include "Base/File.h"
#include "Base/Text.h"
#include "Edit/ClipEdits.h"
#include "Edit/TrackEdits.h"
#include "Format/MIDIFile.h"
#include "Library/FileBrowser.h"

#include <algorithm>
#include <format>

namespace daw {
	namespace {
		constexpr f64 kEmptyLength = 4.0;

		struct MIDIPart {
			std::string name;
			std::vector<Note> notes;
			f64 length = kEmptyLength;
		};

		struct Material {
			std::string name;
			std::string path;
			Ref<Sample> sample;
			std::vector<MIDIPart> parts;
		};
	}

	void FileImport::Add(const std::vector<std::filesystem::path>& files, TrackID track, f64 beat, TrackID after) {
		Job job;
		for (const std::filesystem::path& file : files) {
			const std::optional<FileKind> kind = ClassifyFile(file);
			if (kind != FileKind::Audio && kind != FileKind::MIDI)
				continue;
			job.files.push_back(file);
			if (kind == FileKind::Audio)
				mSamples.Request(PathText(file));
		}
		if (job.files.empty())
			return;
		job.track = track;
		job.beat = beat;
		job.after = after;
		job.serial = mDocument.GetSerial();
		mJobs.push_back(std::move(job));
	}

	void FileImport::Update() {
		if (mJobs.empty())
			return;
		const Job& first = mJobs.front();
		if (first.serial != mDocument.GetSerial()) {
			mJobs.erase(mJobs.begin());
			return;
		}
		const bool waits = std::ranges::any_of(first.files, [&](const std::filesystem::path& file) { return ClassifyFile(file) == FileKind::Audio && mSamples.Request(PathText(file)).state == SampleStore::State::Loading; });
		if (waits)
			return;
		const Job job = first;
		mJobs.erase(mJobs.begin());
		Insert(job);
	}

	void FileImport::Insert(const Job& job) {
		Result result;
		std::vector<Material> materials;
		for (const std::filesystem::path& file : job.files) {
			Material material;
			material.name = PathText(file.stem());
			material.path = PathText(file);
			if (ClassifyFile(file) == FileKind::Audio) {
				const SampleStore::Entry& entry = mSamples.Request(material.path);
				if (!entry.sample) {
					result.errors.push_back(std::format("{}: {}", PathText(file.filename()), entry.error));
					continue;
				}
				material.sample = entry.sample;
			} else {
				std::string data;
				MIDIFile midi;
				Status status = ReadFile(file, data);
				if (status)
					status = ReadMIDIFile(data, midi);
				if (!status) {
					result.errors.push_back(std::format("{}: {}", PathText(file.filename()), status.message));
					continue;
				}
				for (const MIDIFile::Track& track : midi.tracks)
					material.parts.push_back({track.name, track.notes, std::max(midi.GetLength(), 1.0)});
				if (material.parts.empty())
					material.parts.emplace_back();
			}
			materials.push_back(std::move(material));
		}

		if (!materials.empty()) {
			mDocument.Apply(materials.size() > 1 ? "Insert Files" : "Insert File", [&](Draft& draft) {
				const Track* target = find::TrackByID(draft.Get(), job.track);
				const bool one = target && edits::AcceptsClips(*target);
				TrackID after = job.after;
				const auto getTrack = [&](const std::string& name) {
					if (!one)
						after = edits::AddTrack(draft, after, name);
					return one ? job.track : after;
				};
				f64 beat = job.beat;
				for (const Material& material : materials) {
					const auto keep = [&](ClipID clip) {
						result.clips.push_back(clip);
						const Clip& made = *find::ClipByID(draft.Get(), clip).clip;
						return clips::GetEnd(made, MakeTempoMap(draft.Get()));
					};
					f64 end = beat;
					if (material.sample) {
						AudioClip audio;
						audio.path = material.path;
						audio.length = material.sample->GetSeconds();
						audio.fileLength = audio.length;
						end = keep(edits::AddAudioClip(draft, getTrack(material.name), beat, std::move(audio), material.name));
					} else if (one || material.parts.size() == 1) {
						MIDIFile whole;
						f64 length = 0.0;
						for (const MIDIPart& part : material.parts) {
							whole.tracks.push_back({part.name, part.notes});
							length = std::max(length, part.length);
						}
						end = keep(edits::AddMIDIClip(draft, getTrack(material.name), beat, length, material.name, MergeTracks(whole)));
					} else {
						for (const MIDIPart& part : material.parts) {
							const std::string name = part.name.empty() ? material.name : part.name;
							end = keep(edits::AddMIDIClip(draft, getTrack(name), beat, part.length, name, part.notes));
						}
					}
					if (one)
						beat = end;
				}
			});
		}
		mResult = std::move(result);
	}
}
