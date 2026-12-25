#include "Edit/Clone.h"

#include <algorithm>
#include <functional>
#include <unordered_map>

namespace daw::edits {
	namespace {
		using SequenceFinder = std::function<const Sequence*(SequenceID)>;

		class Cloner {
		public:
			explicit Cloner(Draft* draft, SequenceFinder findSequence = {}) : mDraft(draft), mFindSequence(std::move(findSequence)) {}

			std::shared_ptr<Device> CopyDevice(const Device& source) {
				auto device = std::make_shared<Device>(source);
				device->id = Renew(source.id);
				CopyCurves(device->curves);
				if (Plugin* plugin = device->GetPlugin())
					plugin->state = std::make_shared<PluginStateCell>(*plugin->state);
				if (Rack* rack = device->GetRack()) {
					for (Ref<Chain>& chain : rack->chains) {
						auto copy = std::make_shared<Chain>(*chain);
						copy->id = Renew(chain->id);
						CopyCurves(copy->curves);
						CopyDevices(copy->devices);
						chain = copy;
					}
				}
				return device;
			}

			std::shared_ptr<Clip> CopyClip(const Clip& source) {
				auto clip = std::make_shared<Clip>(source);
				clip->id = Renew(source.id);
				if (MIDIClip* midi = clip->GetMIDI())
					midi->sequence = CopySequence(midi->sequence);
				return clip;
			}

			std::shared_ptr<Track> CopyTrack(const Track& source) {
				auto track = std::make_shared<Track>(source);
				track->id = Renew(source.id);
				CopyCurves(track->curves);
				CopyDevices(track->devices);
				for (Ref<Clip>& clip : track->clips)
					clip = CopyClip(*clip);
				for (Ref<Track>& child : track->children)
					child = CopyTrack(*child);
				return track;
			}

			void Relink(Track& track) {
				RelinkDevices(track.devices);
				for (Ref<Track>& child : track.children)
					Relink(const_cast<Track&>(*child));
			}

			// copies made above, not shared yet
			void RelinkDevices(std::vector<Ref<Device>>& devices) {
				for (Ref<Device>& device : devices)
					Relink(const_cast<Device&>(*device));
			}

			std::vector<Ref<Sequence>> TakeSequences() { return std::move(mSequences); }
		private:
			template <typename Tag>
			ID<Tag> Renew(ID<Tag> old) {
				const ID<Tag> fresh = ID<Tag>::New();
				mRenewed[old.value] = fresh.value;
				if (mDraft)
					mDraft->AddCopy(old.value, fresh.value);
				return fresh;
			}

			void CopyDevices(std::vector<Ref<Device>>& devices) {
				for (Ref<Device>& device : devices)
					device = CopyDevice(*device);
			}

			static void CopyCurves(std::vector<Ref<Curve>>& curves) {
				for (Ref<Curve>& curve : curves) {
					auto copy = std::make_shared<Curve>(*curve);
					for (CurvePoint& point : copy->points)
						point.id = PointID::New();
					curve = copy;
				}
			}

			SequenceID CopySequence(SequenceID id) {
				const auto [entry, isNew] = mRenewed.try_emplace(id.value, 0);
				if (isNew) {
					auto copy = std::make_shared<Sequence>();
					if (const Sequence* source = mFindSequence(id))
						copy->notes = source->notes;
					copy->id = SequenceID::New();
					for (Note& note : copy->notes)
						note.id = NoteID::New();
					entry->second = copy->id.value;
					mSequences.push_back(copy);
				}
				return {entry->second};
			}

			void Relink(ParamRef& param) const {
				const auto found = mRenewed.find(param.owner.value);
				if (found != mRenewed.end())
					param.owner.value = found->second;
			}

			void Relink(Device& device) {
				if (Rack* rack = device.GetRack()) {
					for (Mapping& mapping : rack->mappings)
						Relink(mapping.target);
					for (Ref<Chain>& chain : rack->chains)
						RelinkDevices(const_cast<Chain&>(*chain).devices);
				}
				if (Modulator* modulator = device.GetModulator()) {
					for (ModulatorTarget& target : modulator->targets)
						Relink(target.param);
				}
				if (Sidechain* sidechain = device.GetSidechain()) {
					const auto found = mRenewed.find(sidechain->source.value);
					if (found != mRenewed.end())
						sidechain->source.value = found->second;
				}
			}

			Draft* mDraft;
			SequenceFinder mFindSequence;
			std::unordered_map<u64, u64> mRenewed;
			std::vector<Ref<Sequence>> mSequences;
		};
	}

	std::vector<Ref<Device>> CloneDevices(const std::vector<Ref<Device>>& devices, Draft* draft) {
		Cloner cloner(draft);
		std::vector<Ref<Device>> copies;
		for (const Ref<Device>& device : devices)
			copies.push_back(cloner.CopyDevice(*device));
		cloner.RelinkDevices(copies);
		return copies;
	}

	ClipCopies CloneClips(Draft& draft, const std::vector<Ref<Clip>>& clips, const std::vector<Ref<Sequence>>& sequences) {
		Cloner cloner(&draft, [&](SequenceID id) -> const Sequence* {
			const auto found = std::find_if(sequences.begin(), sequences.end(), [&](const Ref<Sequence>& sequence) { return sequence->id == id; });
			return found != sequences.end() ? found->get() : nullptr;
		});
		ClipCopies copies;
		for (const Ref<Clip>& clip : clips)
			copies.clips.push_back(cloner.CopyClip(*clip));
		copies.sequences = cloner.TakeSequences();
		return copies;
	}

	TrackCopies CloneTracks(Draft& draft, const std::vector<TrackID>& ids) {
		Cloner cloner(&draft, [&](SequenceID id) { return find::SequenceByID(draft.Get(), id); });
		std::vector<std::shared_ptr<Track>> tracks;
		for (const TrackID id : ids)
			tracks.push_back(cloner.CopyTrack(*find::TrackByID(draft.Get(), id)));
		TrackCopies copies;
		for (const std::shared_ptr<Track>& track : tracks) {
			cloner.Relink(*track);
			copies.tracks.push_back(track);
		}
		copies.sequences = cloner.TakeSequences();
		return copies;
	}

	void AddSequences(Draft& draft, const std::vector<Ref<Sequence>>& sequences) {
		if (sequences.empty())
			return;
		std::vector<Ref<Sequence>>& all = draft.EditProject().sequences;
		all.insert(all.end(), sequences.begin(), sequences.end());
		std::sort(all.begin(), all.end(), [](const Ref<Sequence>& a, const Ref<Sequence>& b) { return a->id < b->id; });
	}

	Ref<Project> Freeze(const Ref<Project>& project) {
		Draft draft(project);
		const auto freeze = [&](const Track& track) {
			find::ForEachDevice(track.devices, [&](const Device& device) {
				if (device.GetPlugin())
					draft.EditDevice(device.id)->GetPlugin()->state = std::make_shared<PluginStateCell>(*device.GetPlugin()->state);
			});
		};
		// walk the old version (edits free nodes of the draft)
		find::ForEachTrack(project->tracks, [&](const Track& track, u32) { freeze(track); });
		freeze(*project->master);
		return draft.Finish();
	}
}
