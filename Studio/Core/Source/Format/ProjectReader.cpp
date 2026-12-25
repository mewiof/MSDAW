#include "Format/ProjectFile.h"

#include "Base/JSON.h"
#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Edit/ClipEdits.h"
#include "Format/FormatShared.h"

#include <algorithm>
#include <format>
#include <unordered_map>

namespace daw {
	class ProjectReader {
	public:
		ProjectReader(const std::filesystem::path& folder, ProjectFile& out) : mSamples(folder), mOut(out) {}

		void Run(const JSONValue& root) {
			auto project = std::make_shared<Project>();
			project->bpm = params::Clamp(GetMixerSpec(MixerParam::BPM), root["bpm"].AsNumber(120.0));
			ReadSignature(root["signature"], project->signature);
			for (const JSONValue& entry : root["sequences"].Items())
				ReadSequence(entry);
			project->master = ReadTrack(root["master"], TrackKind::Master);
			for (const JSONValue& entry : root["tracks"].Items())
				project->tracks.push_back(ReadTrack(entry, TrackKind::Track));
			for (const auto& [id, sequence] : mSequences)
				project->sequences.push_back(sequence);
			std::sort(project->sequences.begin(), project->sequences.end(), [](const Ref<Sequence>& a, const Ref<Sequence>& b) { return a->id < b->id; });
			ReadView(root["view"]);

			Draft draft(std::move(project));
			Relink(draft);
			format::BindParamNames(draft, mOut.warnings);
			mOut.project = draft.Finish();
		}
	private:
		template <typename IDType>
		IDType Renew(const JSONValue& id) {
			const IDType fresh = IDType::New();
			if (id.AsInteger() > 0)
				mRenewed[(u64)id.AsInteger()] = fresh.value;
			return fresh;
		}

		u64 FindRenewed(u64 id) const {
			const auto found = mRenewed.find(id);
			return found != mRenewed.end() ? found->second : 0;
		}

		static ParamKey ReadKey(const JSONValue& value) {
			return (ParamKey)std::clamp<i64>(value.AsInteger(kUnresolvedParam), 0, kUnresolvedParam);
		}

		static ParamRef ReadParam(const JSONValue& value) {
			ParamRef param;
			param.owner.value = (u64)value["owner"].AsInteger();
			param.key = ReadKey(value["key"]);
			param.name = value["param"].AsString();
			return param;
		}

		static void ReadSignature(const JSONValue& value, TimeSignature& signature) {
			const i64 numerator = value.At(0).AsInteger(4);
			const i64 denominator = value.At(1).AsInteger(4);
			signature.numerator = (u32)std::clamp<i64>(numerator, 1, 32);
			for (const u32 allowed : {1u, 2u, 4u, 8u, 16u, 32u}) {
				if (denominator == allowed)
					signature.denominator = allowed;
			}
		}

		static bool ReadGrid(const JSONValue& value, GridSetting& grid) {
			if (!value.IsArray())
				return false;
			grid.numerator = (u32)std::clamp<i64>(value.At(0).AsInteger(1), 1, format::kFinestGrid);
			grid.denominator = (u32)std::clamp<i64>(value.At(1).AsInteger(4), 1, format::kFinestGrid);
			grid.automatic = value.At(2).AsBool();
			return true;
		}

		static void ReadMixer(const JSONValue& value, Mixer& mixer) {
			mixer.volumeDb = params::Clamp(GetMixerSpec(MixerParam::Volume), value["volume"].AsNumber(0.0));
			mixer.pan = params::Clamp(GetMixerSpec(MixerParam::Pan), value["pan"].AsNumber(0.0));
			mixer.mute = value["mute"].AsBool();
			mixer.solo = value["solo"].AsBool();
		}

		template <typename Bind>
		void ReadCurves(const JSONValue& value, std::vector<Ref<Curve>>& curves, Bind&& bind) {
			for (const JSONValue& entry : value.Items()) {
				auto curve = std::make_shared<Curve>();
				curve->name = entry["param"].AsString();
				for (const JSONValue& point : entry["points"].Items())
					curve->points.push_back({PointID::New(), format::LimitTime(point.At(0).AsNumber()), point.At(1).AsNumber(), std::clamp(point.At(2).AsFloat(), -curves::kMaxTension, curves::kMaxTension)});
				if (!bind(entry, *curve)) {
					mOut.warnings.push_back(std::format("Automation of \"{}\" dropped (no such parameter)", curve->name));
					continue;
				}
				std::stable_sort(curve->points.begin(), curve->points.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.beat < b.beat; });
				if (!curve->points.empty())
					curves.push_back(curve);
			}
		}

		void ReadMixerCurves(const JSONValue& value, std::vector<Ref<Curve>>& curves, bool master) {
			ReadCurves(value, curves, [&](const JSONValue&, Curve& curve) {
				for (const MixerParam param : {MixerParam::Volume, MixerParam::Pan, MixerParam::BPM}) {
					if (curve.name == GetMixerSpec(param).id && (param != MixerParam::BPM || master)) {
						curve.key = (ParamKey)param;
						format::LimitValues(curve, &GetMixerSpec(param));
						return true;
					}
				}
				return false;
			});
		}

		Ref<Track> ReadTrack(const JSONValue& value, TrackKind kind) {
			auto track = std::make_shared<Track>();
			track->id = Renew<TrackID>(value["id"]);
			track->kind = kind == TrackKind::Track && value["group"].AsBool() ? TrackKind::Group : kind;
			track->name = value["name"].AsString();
			if (track->IsMaster() && track->name.empty())
				track->name = "Master";
			track->color = ParseColor(value["color"].AsString());
			ReadMixer(value, track->mixer);
			ReadMixerCurves(value["automation"], track->curves, track->IsMaster());
			ReadCurves(value["unresolved"], track->unresolved, [](const JSONValue&, Curve& curve) {
				curve.key = kUnresolvedParam;
				return true;
			});
			ReadDevices(value["devices"], track->devices);
			if (track->kind == TrackKind::Track) {
				for (const JSONValue& entry : value["clips"].Items())
					ReadClip(entry, *track);
				format::SortTrack(*track);
			}
			if (track->IsGroup()) {
				for (const JSONValue& entry : value["tracks"].Items())
					track->children.push_back(ReadTrack(entry, TrackKind::Track));
			}

			if (const JSONValue& view = value["view"]; view.IsObject()) {
				TrackView& entry = mOut.view.tracks[track->id];
				entry.folded = view["folded"].AsBool();
				entry.height = std::clamp(view["height"].AsFloat(), 0.0f, 1000.0f);
				entry.automation = view["automation"].AsBool();
				if (view["shown"].IsObject())
					entry.shown = ReadParam(view["shown"]);
			}
			return track;
		}

		void ReadSequence(const JSONValue& value) {
			auto sequence = std::make_shared<Sequence>();
			sequence->id = SequenceID::New();
			for (const JSONValue& entry : value["notes"].Items()) {
				Note note;
				note.start = entry.At(0).AsNumber();
				note.duration = entry.At(1).AsNumber(1.0);
				note.pitch = (u8)std::clamp<i64>(entry.At(2).AsInteger(60), 0, 127);
				note.velocity = (u8)std::clamp<i64>(entry.At(3).AsInteger(100), 1, 127);
				sequence->notes.push_back(format::CleanNote(note));
			}
			clips::SortNotes(sequence->notes);
			mSequences[value["id"].AsInteger()] = sequence;
		}

		void ReadClip(const JSONValue& value, Track& track) {
			auto clip = std::make_shared<Clip>();
			clip->id = ClipID::New();
			clip->name = value["name"].AsString();
			clip->start = format::LimitTime(value["start"].AsNumber());
			clip->enabled = value["enabled"].AsBool(true);
			if (value["file"].IsString()) {
				AudioClip audio;
				audio.path = mSamples.Find(value["relative"].AsString(), value["file"].AsString());
				audio.length = format::LimitTime(value["length"].AsNumber());
				audio.offset = format::LimitTime(value["offset"].AsNumber());
				audio.fileLength = format::LimitTime(value["fileLength"].AsNumber());
				audio.reversed = value["reversed"].AsBool();
				audio.gainDb = value["gain"].AsFloat();
				audio.semitones = value["semitones"].AsNumber();
				audio.cents = value["cents"].AsNumber();
				audio.fadeIn = format::LimitTime(value["fadeIn"].AsNumber());
				audio.fadeOut = format::LimitTime(value["fadeOut"].AsNumber());
				if (const JSONValue& warp = value["warp"]; warp.IsObject()) {
					audio.warp.enabled = warp["enabled"].AsBool();
					audio.warp.mode = (WarpMode)std::clamp<i64>(warp["mode"].AsInteger(), 0, (i64)WarpMode::ComplexPro);
					audio.warp.bpm = warp["bpm"].AsNumber(audio.warp.bpm);
					audio.warp.envelope = warp["envelope"].AsFloat(audio.warp.envelope);
					audio.warp.grainMs = warp["grainMs"].AsFloat(audio.warp.grainMs);
					audio.warp.fluctuation = warp["fluctuation"].AsFloat(audio.warp.fluctuation);
					audio.warp.formants = warp["formants"].AsFloat(audio.warp.formants);
				}
				edits::KeepInRange(audio);
				clip->content = std::move(audio);
			} else {
				const i64 id = value["sequence"].AsInteger();
				Ref<Sequence>& sequence = mSequences[id];
				if (!sequence) {
					mOut.warnings.push_back(std::format("Notes of clip \"{}\" on \"{}\" are missing", clip->name, track.name));
					auto empty = std::make_shared<Sequence>();
					empty->id = SequenceID::New();
					sequence = empty;
				}
				clip->content = MIDIClip{sequence->id, std::max(format::LimitTime(value["length"].AsNumber(4.0)), clips::kMinLength), format::LimitTime(value["offset"].AsNumber())};
			}
			GridSetting grid;
			if (ReadGrid(value["grid"], grid))
				mOut.view.clipGrids[clip->id] = grid;
			track.clips.push_back(clip);
		}

		void ReadDevices(const JSONValue& value, std::vector<Ref<Device>>& devices) {
			for (const JSONValue& entry : value.Items()) {
				if (Ref<Device> device = ReadDevice(entry))
					devices.push_back(std::move(device));
			}
		}

		Ref<Device> ReadDevice(const JSONValue& value) {
			const JSONValue& plugin = value["plugin"];
			const DeviceType* type = FindDeviceType(value["type"].AsString());
			if (!type && !plugin.IsObject()) {
				mOut.warnings.push_back(std::format("Unknown device \"{}\" (skipped)", value["type"].AsString()));
				return nullptr;
			}
			auto device = std::make_shared<Device>(type ? *MakeDevice(type->id) : Device());
			device->id = Renew<DeviceID>(value["id"]);
			device->name = value["name"].AsString();
			device->enabled = value["enabled"].AsBool(true);
			for (const JSONValue::Member& setting : value["view"].Members())
				mOut.view.devices[device->id].Set(setting.first, setting.second.AsNumber());

			if (type) {
				for (const JSONValue::Member& entry : value["values"].Members()) {
					if (const ParamSpec* spec = FindParam(*type, entry.first))
						device->values[spec->key] = params::Clamp(*spec, entry.second.AsNumber(spec->initial));
				}
				ReadCurves(value["automation"], device->curves, [&](const JSONValue&, Curve& curve) {
					const ParamSpec* spec = FindParam(*type, curve.name);
					if (!spec)
						return false;
					curve.key = spec->key;
					format::LimitValues(curve, spec);
					return true;
				});
			} else {
				ReadCurves(value["automation"], device->curves, [](const JSONValue& entry, Curve& curve) {
					curve.key = ReadKey(entry["key"]);
					format::LimitValues(curve, nullptr);
					return curve.key != kUnresolvedParam;
				});
				ReadPlugin(plugin, device->extra.emplace<Plugin>());
			}
			if (Rack* rack = device->GetRack())
				ReadRack(value["rack"], *rack);
			if (Modulator* modulator = device->GetModulator())
				ReadModulator(value, *modulator);
			if (Sidechain* sidechain = device->GetSidechain()) {
				sidechain->source.value = (u64)value["source"].AsInteger();
				sidechain->sourceName = value["sourceName"].AsString();
			}
			return device;
		}

		void ReadPlugin(const JSONValue& value, Plugin& plugin) {
			plugin.ref.format = value["format"].AsString() == "VST2" ? PluginFormat::VST2 : PluginFormat::VST3;
			plugin.ref.path = value["path"].AsString();
			plugin.ref.classID = value["class"].AsString();
			plugin.ref.name = value["name"].AsString();
			plugin.ref.instrument = value["instrument"].AsBool();
			if (value["scaling"].IsString())
				plugin.scaling = value["scaling"].AsString() == "native" ? EditorScaling::Native : EditorScaling::Scaled;
			plugin.makesNotes = value["makesNotes"].AsBool();
			for (const JSONValue& key : value["panel"].Items())
				plugin.panel.push_back(ReadKey(key));
			for (const JSONValue& entry : value["values"].Items())
				plugin.values.push_back({ReadKey(entry.At(0)), std::clamp(entry.At(1).AsNumber(), 0.0, 1.0)});
			std::sort(plugin.values.begin(), plugin.values.end(), [](const PluginParamValue& a, const PluginParamValue& b) { return a.key < b.key; });
			for (const JSONValue& index : value["legacyPanel"].Items())
				plugin.legacyPanel.push_back(ReadKey(index));
			for (const JSONValue& entry : value["legacyValues"].Items())
				plugin.legacyValues.push_back({ReadKey(entry.At(0)), entry.At(1).AsNumber()});

			auto state = std::make_shared<PluginState>();
			state->program = value["program"].AsBool();
			if (!DecodeBase64(value["state"].AsString(), state->data) || !DecodeBase64(value["controllerState"].AsString(), state->controller))
				mOut.warnings.push_back(std::format("Settings of \"{}\" are damaged (using defaults)", plugin.ref.name));
			else if (!state->data.empty() || !state->controller.empty())
				plugin.state->latest = state;
		}

		void ReadRack(const JSONValue& value, Rack& rack) {
			rack.color = ParseColor(value["color"].AsString());
			rack.macroCount = (u32)std::clamp<i64>(value["macroCount"].AsInteger(rack.macroCount), 1, kMacroCount);
			for (const JSONValue& entry : value["macros"].Items()) {
				const i64 index = entry["index"].AsInteger(-1);
				if (index >= 0 && index < kMacroCount)
					rack.macros[(usize)index] = {entry["title"].AsString(), ParseColor(entry["color"].AsString())};
			}
			for (const JSONValue& entry : value["mappings"].Items()) {
				const i64 macro = entry["macro"].AsInteger(-1);
				if (macro >= 0 && macro < kMacroCount)
					rack.mappings.push_back({(u32)macro, ReadParam(entry), entry["minimum"].AsNumber(0.0), entry["maximum"].AsNumber(1.0)});
			}
			std::vector<Ref<Chain>> chains;
			for (const JSONValue& entry : value["chains"].Items()) {
				auto chain = std::make_shared<Chain>();
				chain->id = Renew<ChainID>(entry["id"]);
				chain->name = entry["name"].AsString();
				chain->color = ParseColor(entry["color"].AsString());
				ReadMixer(entry, chain->mixer);
				ReadMixerCurves(entry["automation"], chain->curves, false);
				ReadDevices(entry["devices"], chain->devices);
				chains.push_back(chain);
			}
			if (!chains.empty())
				rack.chains = std::move(chains);
		}

		void ReadModulator(const JSONValue& value, Modulator& modulator) {
			modulator.seed = (u32)std::clamp<i64>(value["seed"].AsInteger(++mModulators), 0, 0xFFFFFFFF);
			for (usize i = 0; i < modulator.lanes.size(); ++i) {
				const JSONValue& source = value["lanes"].At(i);
				ModulatorLane& lane = modulator.lanes[i];
				for (u32 step = 0; step < kModulatorSteps; ++step) {
					lane.levels[step] = std::clamp(source["levels"].At(step).AsFloat(lane.levels[step]), 0.0f, 1.0f);
					lane.heights[step] = std::clamp(source["heights"].At(step).AsFloat(lane.heights[step]), 0.0f, 1.0f);
					lane.curves[step] = (u8)std::clamp<i64>(source["curves"].At(step).AsInteger(lane.curves[step]), 0, 255);
				}
			}
			for (const JSONValue& entry : value["targets"].Items())
				modulator.targets.push_back({ReadParam(entry), entry["minimum"].AsNumber(0.0), entry["maximum"].AsNumber(1.0), entry["enabled"].AsBool(true)});
		}

		void ReadView(const JSONValue& value) {
			ProjectView& view = mOut.view;
			view.pixelsPerBeat = std::clamp(value["pixelsPerBeat"].AsNumber(view.pixelsPerBeat), 1.0, 100000.0);
			view.scrollBeat = format::LimitTime(value["scrollBeat"].AsNumber());
			view.scrollY = std::max(value["scrollY"].AsNumber(), 0.0);
			ReadGrid(value["grid"], view.grid);
			view.selectionStart = format::LimitTime(value["selection"].At(0).AsNumber());
			view.selectionEnd = std::max(format::LimitTime(value["selection"].At(1).AsNumber()), view.selectionStart);
			view.loopEnabled = value["loopEnabled"].AsBool();
			view.loopStart = format::LimitTime(value["loop"].At(0).AsNumber(0.0));
			view.loopEnd = std::max(format::LimitTime(value["loop"].At(1).AsNumber(4.0)), view.loopStart);
		}

		void Relink(Draft& draft) {
			std::vector<DeviceID> holders;
			const auto collect = [&](const Device& device) {
				if (device.GetRack() || device.GetModulator() || device.GetSidechain())
					holders.push_back(device.id);
			};
			find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) { find::ForEachDevice(track.devices, collect); });
			find::ForEachDevice(draft.Get().master->devices, collect);
			for (const DeviceID id : holders) {
				Device& device = *draft.EditDevice(id);
				if (Rack* rack = device.GetRack()) {
					for (Mapping& mapping : rack->mappings)
						mapping.target.owner.value = FindRenewed(mapping.target.owner.value);
				}
				if (Modulator* modulator = device.GetModulator()) {
					for (ModulatorTarget& target : modulator->targets)
						target.param.owner.value = FindRenewed(target.param.owner.value);
				}
				if (Sidechain* sidechain = device.GetSidechain())
					sidechain->source.value = FindRenewed(sidechain->source.value);
			}
			for (auto& [id, view] : mOut.view.tracks) {
				view.shown.owner.value = FindRenewed(view.shown.owner.value);
				view.shown.key = format::FindKey(draft.Get(), view.shown).value_or(kUnresolvedParam);
				if (view.shown.key == kUnresolvedParam)
					view.shown = {};
			}
		}

		format::SampleFinder mSamples;
		ProjectFile& mOut;
		u32 mModulators = 0;
		std::unordered_map<u64, u64> mRenewed;
		std::unordered_map<i64, Ref<Sequence>> mSequences;
	};

	Status ReadProject(std::string_view text, const std::filesystem::path& folder, ProjectFile& out) {
		out = {};
		JSONValue root;
		if (Status status = JSONValue::Parse(text, root); !status)
			return Status::Error("Project is damaged: " + status.message);
		if (root["format"].AsString() != format::kProjectMark)
			return Status::Error("Not an MSDAW project");
		if (root["version"].AsInteger() > format::kProjectVersion)
			return Status::Error("Project was saved by a newer MSDAW. Update the app");
		ProjectReader(folder, out).Run(root);
		return {};
	}
}
