#include "Control/ControlCommands.h"

#include "Base/File.h"
#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Edit/ClipEdits.h"
#include "Edit/CurveEdits.h"
#include "Edit/DeviceEdits.h"
#include "Edit/NoteEdits.h"
#include "Edit/TrackEdits.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <unordered_map>

namespace daw {
	struct ControlCommands::Call {
		Session& session;
		const Hooks& hooks;
		const JSONValue& in;
		JSONWriter& out;
		bool again = false;
		bool waits = false;
		bool invalid = false;

		Document& GetDocument() { return session.GetDocument(); }
		const Project& Get() { return session.GetDocument().Get(); }
		bool Has(std::string_view name) const { return in[name].GetKind() != JSONValue::Kind::Null; }
	};

	namespace {
		using Call = ControlCommands::Call;

		constexpr f64 kLastBeat = 1e6;
		constexpr f64 kLongestTail = 3600.0;
		constexpr f64 kLowestRate = 8000.0;
		constexpr f64 kHighestRate = 384000.0;

		f64 ReadBeat(const JSONValue& value, f64 fallback = 0.0) {
			return std::clamp(value.AsNumber(fallback), 0.0, kLastBeat);
		}

		Status Refuse(Call& call, std::string message) {
			call.invalid = true;
			return Status::Error(std::move(message));
		}

		const Track* FindTrack(Call& call, std::string_view argument, Status& status) {
			const JSONValue& value = call.in[argument];
			const Track* found = nullptr;
			if (value.IsNumber()) {
				found = find::TrackByID(call.Get(), {(u64)value.AsInteger()});
			} else if (EqualsNoCase(value.AsString(), "Master")) {
				found = call.Get().master.get();
			} else {
				find::ForEachTrack(call.Get().tracks, [&](const Track& track, u32) {
					if (!found && EqualsNoCase(track.name, value.AsString()))
						found = &track;
				});
			}
			if (!found)
				status = Status::Error(value.IsNumber() ? std::format("no track {}", value.AsInteger()) : std::format("no track \"{}\"", value.AsString()));
			return found;
		}

		ClipPlace FindClip(Call& call, Status& status) {
			const ClipPlace place = find::ClipByID(call.Get(), {(u64)call.in["clip"].AsInteger()});
			if (!place)
				status = Status::Error(std::format("no clip {}", call.in["clip"].AsInteger()));
			return place;
		}

		DevicePlace FindDevice(Call& call, Status& status) {
			const DevicePlace place = find::DeviceByID(call.Get(), {(u64)call.in["device"].AsInteger()});
			if (!place)
				status = Status::Error(std::format("no device {}", call.in["device"].AsInteger()));
			return place;
		}

		OwnerID FindOwner(Call& call, Status& status) {
			if (!call.in["owner"].IsNumber()) {
				const Track* track = FindTrack(call, "owner", status);
				return track ? OwnerID(track->id) : OwnerID();
			}
			const OwnerID owner = DeviceID{(u64)call.in["owner"].AsInteger()};
			if (!call.session.GetControls().Find(owner))
				status = Status::Error(std::format("no track/chain/device {}", owner.value));
			return owner;
		}

		struct NamedParam {
			ParamRef param;
			std::string name;
		};

		std::vector<NamedParam> ListParams(Call& call, OwnerID owner) {
			const Controls& controls = call.session.GetControls();
			std::vector<NamedParam> params;
			for (ParamRef& param : controls.List(owner)) {
				std::string name = controls.GetName(param);
				params.push_back({std::move(param), std::move(name)});
			}
			return params;
		}

		std::optional<ParamRef> FindParam(const std::vector<NamedParam>& params, std::string_view name, Status& status) {
			ParamKey key = 0;
			const char* end = name.data() + name.size();
			const bool byKey = name.starts_with('#') && std::from_chars(name.data() + 1, end, key) == std::from_chars_result{end, std::errc()};
			const auto found = std::ranges::find_if(params, [&](const NamedParam& entry) { return (byKey && entry.param.key == key) || EqualsNoCase(entry.name, name) || EqualsNoCase(entry.param.name, name); });
			if (found != params.end())
				return found->param;
			status = Status::Error(std::format("no parameter \"{}\"", name));
			return std::nullopt;
		}

		std::optional<f64> ReadValue(Call& call, const ParamRef& param, const JSONValue& value, Status& status) {
			const std::optional<f64> number = value.IsString() ? call.session.GetControls().Parse(param, value.AsString()) : value.IsNumber() ? std::optional(value.AsNumber()) : std::nullopt;
			if (!number)
				status = Status::Error(std::format("not a value for {}", call.session.GetControls().GetName(param)));
			return number;
		}

		std::vector<Note> ReadNotes(const JSONValue& list) {
			std::vector<Note> notes;
			for (const JSONValue& item : list.Items()) {
				Note note;
				note.start = ReadBeat(item["start"]);
				note.duration = std::max(ReadBeat(item["length"], 1.0), edits::kMinNoteLength);
				note.pitch = (u8)std::clamp<i64>(item["pitch"].AsInteger(60), 0, 127);
				note.velocity = (u8)std::clamp<i64>(item["velocity"].AsInteger(100), 1, 127);
				notes.push_back(note);
			}
			return notes;
		}

		Status AskToDiscard(Call& call) {
			if (call.GetDocument().IsModified() && !call.in["discard"].AsBool())
				return Status::Error("the open project has unsaved changes. Save it (or set \"discard\": true)");
			return {};
		}

		const char* GetStateName(PluginHost::State state) {
			switch (state) {
			case PluginHost::State::Running:
				return "running";
			case PluginHost::State::Missing:
				return "missing";
			case PluginHost::State::Failed:
				return "failed";
			default:
				return "loading";
			}
		}

		bool IsLoading(Call& call) {
			bool loading = call.session.IsReadingFiles();
			const auto look = [&](const Device& device) {
				const PluginHost::State state = call.session.GetPlugins().GetState(device.id);
				loading |= device.GetPlugin() && (state == PluginHost::State::None || state == PluginHost::State::Waiting);
			};
			find::ForEachTrack(call.Get().tracks, [&](const Track& track, u32) { find::ForEachDevice(track.devices, look); });
			find::ForEachDevice(call.Get().master->devices, look);
			return loading;
		}

		void WriteDevices(Call& call, const std::vector<Ref<Device>>& devices);

		void WriteDevice(Call& call, const Device& device) {
			JSONWriter& out = call.out;
			out.Field("id", device.id.value).Field("title", GetDeviceTitle(device)).Field("enabled", device.enabled);
			if (const Plugin* plugin = device.GetPlugin()) {
				out.Field("plugin", plugin->ref.name).Field("path", plugin->ref.path).Field("format", plugin->ref.format == PluginFormat::VST2 ? "VST2" : "VST3");
				out.Field("state", GetStateName(call.session.GetPlugins().GetState(device.id)));
				if (const std::string& error = call.session.GetPlugins().GetError(device.id); !error.empty())
					out.Field("error", error);
			} else {
				out.Field("type", device.type);
			}
			if (const Rack* rack = device.GetRack()) {
				out.Key("chains").BeginArray();
				for (const Ref<Chain>& chain : rack->chains) {
					out.BeginObject().Field("id", chain->id.value).Field("name", chain->name).Key("devices");
					WriteDevices(call, chain->devices);
					out.EndObject();
				}
				out.EndArray();
			}
		}

		void WriteDevices(Call& call, const std::vector<Ref<Device>>& devices) {
			call.out.BeginArray();
			for (const Ref<Device>& device : devices) {
				call.out.BeginObject();
				WriteDevice(call, *device);
				call.out.EndObject();
			}
			call.out.EndArray();
		}

		struct ClipFacts {
			TempoMap tempo;
			std::unordered_map<SequenceID, u32> users;
		};

		void WriteClip(Call& call, const Clip& clip, const ClipFacts& facts) {
			JSONWriter& out = call.out;
			out.Field("id", clip.id.value).Field("name", clip.name).Field("start", clip.start).Field("length", clips::GetLength(clip, facts.tempo)).Field("enabled", clip.enabled);
			if (const MIDIClip* midi = clip.GetMIDI()) {
				const Sequence* sequence = find::SequenceByID(call.Get(), midi->sequence);
				out.Field("kind", "midi").Field("offset", midi->offset).Field("notes", (u32)(sequence ? sequence->notes.size() : 0)).Field("linked", facts.users.at(midi->sequence));
			} else {
				const AudioClip& audio = *clip.GetAudio();
				out.Field("kind", "audio").Field("file", audio.path).Field("offsetSeconds", audio.offset).Field("lengthSeconds", audio.length).Field("reversed", audio.reversed);
				out.Field("warp", audio.warp.enabled).Field("semitones", audio.semitones).Field("cents", audio.cents).Field("gainDb", audio.gainDb).Field("fadeIn", audio.fadeIn).Field("fadeOut", audio.fadeOut);
			}
		}

		void WriteTrack(Call& call, const Track& track, const ClipFacts& facts) {
			JSONWriter& out = call.out;
			out.BeginObject().Field("id", track.id.value).Field("name", track.name);
			out.Field("kind", track.IsMaster() ? "master" : track.IsGroup() ? "group" : "track");
			if (track.color)
				out.Field("color", GetColorText(track.color));
			out.Field("volumeDb", track.mixer.volumeDb).Field("pan", track.mixer.pan).Field("mute", track.mixer.mute).Field("solo", track.mixer.solo);
			out.Key("automated").BeginArray();
			for (const Ref<Curve>& curve : track.curves)
				out.Value(call.session.GetControls().GetName({track.id, curve->key, curve->name}));
			out.EndArray().Key("devices");
			WriteDevices(call, track.devices);
			if (track.IsGroup()) {
				out.Key("tracks").BeginArray();
				for (const Ref<Track>& child : track.children)
					WriteTrack(call, *child, facts);
				out.EndArray();
			} else if (!track.IsMaster()) {
				out.Key("clips").BeginArray();
				for (const Ref<Clip>& clip : track.clips) {
					out.BeginObject();
					WriteClip(call, *clip, facts);
					out.EndObject();
				}
				out.EndArray();
			}
			out.EndObject();
		}

		void WriteParam(Call& call, const NamedParam& entry) {
			JSONWriter& out = call.out;
			const ParamRef& param = entry.param;
			const Controls& controls = call.session.GetControls();
			const std::optional<ParamSpec> spec = controls.GetSpec(param);
			if (!spec)
				return;
			const f64 value = controls.GetValue(param);
			out.BeginObject().Field("name", entry.name).Field("key", param.key).Field("value", value).Field("text", controls.Format(param, value));
			out.Field("minimum", spec->minimum).Field("maximum", spec->maximum);
			if (!spec->choices.empty()) {
				out.Key("choices").BeginArray();
				for (const std::string& choice : spec->choices)
					out.Value(choice);
				out.EndArray();
			}
			switch (controls.GetDriver(param)) {
			case ParamDriver::Automation:
				out.Field("movedBy", "automation");
				break;
			case ParamDriver::Macro:
				out.Field("movedBy", "macro");
				break;
			case ParamDriver::Modulator:
				out.Field("movedBy", "modulator");
				break;
			default:
				break;
			}
			out.EndObject();
		}

		Status WriteID(Call& call, const char* name, u64 id) {
			call.out.BeginObject().Field(name, id).EndObject();
			return {};
		}

		Status WriteDone(Call& call) {
			call.out.BeginObject().EndObject();
			return {};
		}

		void WriteArguments(JSONWriter& out, std::string_view key, const std::vector<ControlCommands::Argument>& arguments) {
			out.Key(key).BeginArray();
			for (const ControlCommands::Argument& argument : arguments) {
				out.BeginObject().Field("name", argument.name).Field("type", argument.type).Field("description", argument.description).Field("required", argument.required);
				if (!argument.fields.empty())
					WriteArguments(out, "fields", argument.fields);
				out.EndObject();
			}
			out.EndArray();
		}

		Status ListMethods(Call& call) {
			call.out.BeginArray();
			for (const ControlCommands::Method& method : ControlCommands::GetMethods()) {
				call.out.BeginObject().Field("name", method.name).Field("description", method.description);
				WriteArguments(call.out, "arguments", method.arguments);
				call.out.EndObject();
			}
			call.out.EndArray();
			return {};
		}

		Status GetInfo(Call& call) {
			const Project& project = call.Get();
			const ProjectView& view = call.GetDocument().view;
			AudioEngine& engine = call.session.GetEngine();
			call.out.BeginObject().Field("app", "MSDAW").Field("project", call.GetDocument().GetName()).Field("path", PathText(call.GetDocument().GetPath())).Field("modified", call.GetDocument().IsModified());
			call.out.Field("playing", engine.IsPlaying()).Field("recording", call.session.GetRecorder().IsRecording()).Field("beat", engine.GetBeat()).Field("marker", view.selectionStart).Field("bpm", project.bpm);
			call.out.Key("signature").BeginArray().Value(project.signature.numerator).Value(project.signature.denominator).EndArray();
			call.out.Field("sampleRate", engine.GetSampleRate()).Field("loading", IsLoading(call)).Field("exporting", call.session.IsExporting()).EndObject();
			return {};
		}

		Status ListCommands(Call& call) {
			call.out.BeginArray();
			for (const CommandInfo& info : commands::GetAll()) {
				call.out.BeginObject().Field("id", info.id).Field("label", info.label).Field("keys", info.keys);
				if (call.hooks.canRun)
					call.out.Field("enabled", call.hooks.canRun(info.command)).Field("on", call.hooks.isOn(info.command));
				call.out.EndObject();
			}
			call.out.EndArray();
			return {};
		}

		Status RunCommand(Call& call) {
			const Command command = commands::FindByID(call.in["command"].AsString());
			if (command == Command::None)
				return Status::Error(std::format("no command \"{}\" (see app.commands)", call.in["command"].AsString()));
			if (!call.hooks.run)
				return Status::Error("commands need the app's window");
			if (!call.hooks.canRun(command))
				return Status::Error(std::format("\"{}\" can't be used right now", commands::Get(command).label));
			call.hooks.run(command);
			return WriteDone(call);
		}

		Status GetProject(Call& call) {
			const Project& project = call.Get();
			ClipFacts facts = {MakeTempoMap(project), {}};
			find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
				for (const Ref<Clip>& clip : track.clips) {
					if (const MIDIClip* midi = clip->GetMIDI())
						++facts.users[midi->sequence];
				}
			});
			call.out.BeginObject().Field("name", call.GetDocument().GetName()).Field("path", PathText(call.GetDocument().GetPath())).Field("modified", call.GetDocument().IsModified()).Field("bpm", project.bpm);
			call.out.Key("signature").BeginArray().Value(project.signature.numerator).Value(project.signature.denominator).EndArray();
			call.out.Field("end", edits::GetContentEnd(project));
			call.out.Key("tracks").BeginArray();
			for (const Ref<Track>& track : project.tracks)
				WriteTrack(call, *track, facts);
			call.out.EndArray().Key("master");
			WriteTrack(call, *project.master, facts);
			call.out.Key("missingFiles").BeginArray();
			for (const std::string& file : call.session.GetMissingFiles())
				call.out.Value(file);
			call.out.EndArray().EndObject();
			return {};
		}

		Status NewProject(Call& call) {
			if (const Status status = AskToDiscard(call); !status)
				return status;
			call.session.New();
			return WriteDone(call);
		}

		Status OpenProject(Call& call) {
			if (const Status status = AskToDiscard(call); !status)
				return status;
			std::vector<std::string> warnings;
			if (const Status status = call.session.Open(TextPath(call.in["path"].AsString()), warnings); !status)
				return status;
			call.out.BeginObject().Key("warnings").BeginArray();
			for (const std::string& warning : warnings)
				call.out.Value(warning);
			call.out.EndArray().EndObject();
			return {};
		}

		Status SaveProject(Call& call) {
			const std::filesystem::path path = call.Has("path") ? TextPath(call.in["path"].AsString()) : call.GetDocument().GetPath();
			if (path.empty())
				return Status::Error("the project has no file yet. Set \"path\"");
			if (const Status status = call.session.Save(path); !status)
				return status;
			return WriteDone(call);
		}

		Status Undo(Call& call) {
			const History& history = call.GetDocument().GetHistory();
			if (!history.CanUndo())
				return Status::Error("nothing to undo");
			const std::string label = history.GetUndoLabel();
			call.GetDocument().Undo();
			call.out.BeginObject().Field("undone", label).EndObject();
			return {};
		}

		Status Redo(Call& call) {
			const History& history = call.GetDocument().GetHistory();
			if (!history.CanRedo())
				return Status::Error("nothing to redo");
			const std::string label = history.GetRedoLabel();
			call.GetDocument().Redo();
			call.out.BeginObject().Field("redone", label).EndObject();
			return {};
		}

		Status Play(Call& call) {
			if (call.session.IsExporting())
				return Status::Error("wait until the export is done");
			if (call.Has("beat"))
				call.session.SetMarker(ReadBeat(call.in["beat"]));
			call.session.Play();
			return WriteDone(call);
		}

		Status Pause(Call& call) {
			call.session.Pause();
			return WriteDone(call);
		}

		Status Stop(Call& call) {
			call.session.Stop();
			return WriteDone(call);
		}

		Status Seek(Call& call) {
			const f64 beat = ReadBeat(call.in["beat"]);
			call.session.SetMarker(beat);
			if (call.session.GetEngine().IsPlaying())
				call.session.GetEngine().Seek(beat);
			return WriteDone(call);
		}

		Status SetLoop(Call& call) {
			ProjectView& view = call.GetDocument().view;
			const f64 start = call.in["start"].AsNumber(view.loopStart);
			const f64 end = ReadBeat(call.in["end"], view.loopEnd);
			if (end <= start || start < 0.0)
				return Status::Error("loop end must be after loop start");
			view.loopStart = start;
			view.loopEnd = end;
			view.loopEnabled = call.in["enabled"].AsBool(true);
			return WriteDone(call);
		}

		Status SetTempo(Call& call) {
			const i64 numerator = call.in["numerator"].AsInteger(call.Get().signature.numerator);
			const i64 denominator = call.in["denominator"].AsInteger(call.Get().signature.denominator);
			if (numerator < 1 || numerator > 32 || denominator < 1 || denominator > 32 || (denominator & (denominator - 1)) != 0)
				return Status::Error("unsupported time signature");
			const ParamRef tempo = {call.Get().master->id, (ParamKey)MixerParam::BPM, "BPM"};
			if (call.Has("bpm") && call.session.GetControls().GetDriver(tempo) != ParamDriver::None)
				return Status::Error("the tempo is automated (see automation.set)");
			call.GetDocument().Apply(call.Has("bpm") ? "Change Tempo" : "Time Signature", [&](Draft& draft) {
				if (call.Has("bpm"))
					edits::SetParam(draft, tempo, call.in["bpm"].AsNumber());
				if (call.Has("numerator") || call.Has("denominator"))
					draft.EditProject().signature = {(u32)numerator, (u32)denominator};
			});
			return WriteDone(call);
		}

		Status AddTrack(Call& call) {
			Status status;
			const Track* after = call.Has("after") ? FindTrack(call, "after", status) : nullptr;
			if (!status)
				return status;
			const TrackID track = call.GetDocument().Apply("Add Track", [&](Draft& draft) { return edits::AddTrack(draft, after ? after->id : TrackID(), call.in["name"].AsString()); });
			return WriteID(call, "track", track.value);
		}

		Status SetTrack(Call& call) {
			Status status;
			const Track* track = FindTrack(call, "track", status);
			if (!track)
				return status;
			const Color color = ParseColor(call.in["color"].AsString());
			if (!color && !call.in["color"].AsString().empty())
				return Refuse(call, "\"color\" must be like \"#4080C0\" (or \"\" for none)");
			call.GetDocument().Apply("Change Track", [&, id = track->id](Draft& draft) {
				const JSONValue& in = call.in;
				if (call.Has("name"))
					edits::SetTrackName(draft, id, in["name"].AsString());
				if (call.Has("color"))
					edits::SetTrackColor(draft, {id}, color);
				if (call.Has("volumeDb"))
					edits::SetParam(draft, {id, (ParamKey)MixerParam::Volume, {}}, in["volumeDb"].AsNumber());
				if (call.Has("pan"))
					edits::SetParam(draft, {id, (ParamKey)MixerParam::Pan, {}}, in["pan"].AsNumber());
				if (call.Has("mute"))
					edits::SetMute(draft, {id}, in["mute"].AsBool());
				if (call.Has("solo"))
					edits::SetSolo(draft, {id}, in["solo"].AsBool(), false);
			});
			return WriteDone(call);
		}

		Status RemoveTrack(Call& call) {
			Status status;
			const Track* track = FindTrack(call, "track", status);
			if (!track)
				return status;
			if (track->IsMaster())
				return Status::Error("can't delete the master");
			call.GetDocument().Apply("Delete Track", [&, id = track->id](Draft& draft) { edits::RemoveTracks(draft, {id}); });
			return WriteDone(call);
		}

		Status RenderTrack(Call& call) {
			Status status;
			const Track* track = FindTrack(call, "track", status);
			if (!track)
				return status;
			status = call.session.StartRender(track->id, ReadBeat(call.in["start"]), ReadBeat(call.in["end"], edits::GetContentEnd(call.Get())));
			return status ? WriteDone(call) : status;
		}

		Status GetClip(Call& call) {
			Status status;
			const ClipPlace place = FindClip(call, status);
			if (!place)
				return status;
			const MIDIClip* midi = place.clip->GetMIDI();
			ClipFacts facts = {MakeTempoMap(call.Get()), {}};
			if (midi)
				facts.users[midi->sequence] = find::CountSequenceUsers(call.Get(), midi->sequence);
			call.out.BeginObject();
			WriteClip(call, *place.clip, facts);
			call.out.Field("track", place.track->id.value);
			if (midi) {
				call.out.Key("content").BeginArray();
				for (const Note& note : find::SequenceByID(call.Get(), midi->sequence)->notes)
					call.out.BeginObject().Field("start", note.start).Field("length", note.duration).Field("pitch", (u32)note.pitch).Field("velocity", (u32)note.velocity).EndObject();
				call.out.EndArray();
			}
			call.out.EndObject();
			return {};
		}

		Status AddNotes(Call& call) {
			Status status;
			const Track* track = FindTrack(call, "track", status);
			if (!track)
				return status;
			if (!edits::AcceptsClips(*track))
				return Status::Error("groups/the master can't have clips");
			const f64 length = ReadBeat(call.in["length"]);
			if (length < clips::kMinLength)
				return Status::Error("the clip is too short");
			const std::string name = call.Has("name") ? call.in["name"].AsString() : track->name;
			const ClipID clip = call.GetDocument().Apply("Add MIDI Clip", [&](Draft& draft) { return edits::AddMIDIClip(draft, track->id, ReadBeat(call.in["start"]), length, name, ReadNotes(call.in["notes"])); });
			return WriteID(call, "clip", clip.value);
		}

		Status AddFile(Call& call) {
			Status status;
			const Track* track = FindTrack(call, "track", status);
			if (!track)
				return status;
			if (!edits::AcceptsClips(*track))
				return Status::Error("groups/the master can't have clips");
			const std::filesystem::path path = MakeAbsolute(TextPath(call.in["path"].AsString()));
			SampleStore& samples = call.session.GetSamples();
			if (!call.again)
				samples.Refresh(PathText(path));
			const SampleStore::Entry& entry = samples.Request(PathText(path));
			call.waits = samples.IsLoading(PathText(path));
			if (call.waits)
				return {};
			if (!entry.sample)
				return Status::Error(entry.error);
			AudioClip audio;
			audio.path = PathText(path);
			audio.length = entry.sample->GetSeconds();
			audio.fileLength = audio.length;
			const ClipID clip = call.GetDocument().Apply("Add Audio Clip", [&](Draft& draft) { return edits::AddAudioClip(draft, track->id, ReadBeat(call.in["start"]), audio, PathText(path.stem())); });
			return WriteID(call, "clip", clip.value);
		}

		Status SetNotes(Call& call) {
			Status status;
			const ClipPlace place = FindClip(call, status);
			if (!place)
				return status;
			const MIDIClip* midi = place.clip->GetMIDI();
			if (!midi)
				return Status::Error("not a MIDI clip");
			call.GetDocument().Apply("Change Notes", [&, sequence = midi->sequence](Draft& draft) {
				edits::NoteIDs old;
				for (const Note& note : find::SequenceByID(draft.Get(), sequence)->notes)
					old.push_back(note.id);
				edits::DeleteNotes(draft, sequence, old);
				edits::PasteNotes(draft, sequence, ReadNotes(call.in["notes"]), 0.0);
			});
			return WriteDone(call);
		}

		Status SetClip(Call& call) {
			Status status;
			const ClipPlace place = FindClip(call, status);
			if (!place)
				return status;
			const Track* track = call.Has("track") ? FindTrack(call, "track", status) : place.track;
			if (!track)
				return status;
			if (!edits::AcceptsClips(*track))
				return Status::Error("groups/the master can't have clips");
			call.GetDocument().Apply("Change Clip", [&, id = place.clip->id, target = track->id, start = place.clip->start](Draft& draft) {
				const JSONValue& in = call.in;
				if (call.Has("start") || call.Has("track"))
					edits::MoveClips(draft, {{id, target, ReadBeat(in["start"], start)}});
				if (call.Has("length"))
					edits::ResizeClipRight(draft, id, find::ClipByID(draft.Get(), id).clip->start + ReadBeat(in["length"]), clips::kMinLength);
				if (call.Has("name"))
					edits::SetClipNames(draft, {id}, in["name"].AsString());
				if (call.Has("enabled"))
					edits::SetClipsEnabled(draft, {id}, in["enabled"].AsBool());
				if (call.Has("warp"))
					edits::SetWarpEnabled(draft, {id}, in["warp"].AsBool());
				edits::EditAudioClips(draft, {id}, [&](AudioClip& audio, const Clip&) {
					audio.semitones = in["semitones"].AsNumber(audio.semitones);
					audio.cents = in["cents"].AsNumber(audio.cents);
					audio.gainDb = in["gainDb"].AsFloat(audio.gainDb);
					audio.fadeIn = in["fadeIn"].AsNumber(audio.fadeIn);
					audio.fadeOut = in["fadeOut"].AsNumber(audio.fadeOut);
				});
			});
			return WriteDone(call);
		}

		Status RemoveClip(Call& call) {
			Status status;
			const ClipPlace place = FindClip(call, status);
			if (!place)
				return status;
			call.GetDocument().Apply("Delete Clip", [&, id = place.clip->id](Draft& draft) { edits::DeleteClips(draft, {id}); });
			return WriteDone(call);
		}

		Status ListDeviceTypes(Call& call) {
			call.out.BeginArray();
			for (const DeviceType& type : GetDeviceTypes()) {
				call.out.BeginObject().Field("type", type.id).Field("title", type.title).Field("description", type.description).EndObject();
			}
			call.out.EndArray();
			return {};
		}

		Status ListPlugins(Call& call) {
			call.out.BeginArray();
			for (const PluginInfo& plugin : call.session.GetCatalog().GetPlugins())
				call.out.BeginObject().Field("name", plugin.ref.name).Field("format", plugin.ref.format == PluginFormat::VST2 ? "VST2" : "VST3").Field("instrument", plugin.ref.instrument).Field("path", plugin.ref.path).EndObject();
			call.out.EndArray();
			return {};
		}

		Status AddDevice(Call& call) {
			Status status;
			const OwnerID owner = FindOwner(call, status);
			if (!status)
				return status;
			Ref<Device> device;
			if (call.Has("type")) {
				for (const DeviceType& type : GetDeviceTypes()) {
					if (EqualsNoCase(type.id, call.in["type"].AsString()) || EqualsNoCase(type.title, call.in["type"].AsString()))
						device = MakeDevice(type.id);
				}
				if (!device)
					return Status::Error(std::format("no device \"{}\" (see device.types)", call.in["type"].AsString()));
			} else if (call.Has("plugin")) {
				const std::string& wanted = call.in["plugin"].AsString();
				for (const PluginInfo& plugin : call.session.GetCatalog().GetPlugins()) {
					if (EqualsNoCase(plugin.ref.path, wanted) || (EqualsNoCase(plugin.ref.name, wanted) && (!device || plugin.ref.format == PluginFormat::VST3)))
						device = MakePluginDevice(plugin.ref);
				}
				if (!device)
					return Status::Error(std::format("no plugin \"{}\" (see plugin.list)", wanted));
			} else {
				return Status::Error("set \"type\" or \"plugin\"");
			}
			const usize index = call.Has("index") ? (usize)std::max<i64>(call.in["index"].AsInteger(), 0) : (usize)-1;
			if (call.session.GetControls().Find(owner).device || !edits::CanHold(call.Get(), owner, *device))
				return Status::Error("can't add it there");
			call.GetDocument().Apply(std::format("Add {}", GetDeviceTitle(*device)), [&](Draft& draft) { edits::InsertDevice(draft, owner, index, device); });
			return WriteID(call, "device", device->id.value);
		}

		Status GetDevice(Call& call) {
			Status status;
			const DevicePlace place = FindDevice(call, status);
			if (!place)
				return status;
			const std::vector<std::string> filter = SplitWords(call.in["filter"].AsString());
			call.out.BeginObject();
			WriteDevice(call, *place.device);
			call.out.Field("track", place.track->id.value).Key("parameters").BeginArray();
			for (const NamedParam& param : ListParams(call, place.device->id)) {
				if (HasWords(Lower(param.name), filter))
					WriteParam(call, param);
			}
			call.out.EndArray().EndObject();
			return {};
		}

		Status SetDevice(Call& call) {
			Status status;
			const DevicePlace place = FindDevice(call, status);
			if (!place)
				return status;
			const DeviceID id = place.device->id;
			std::vector<Controls::Turn> turns;
			const std::vector<NamedParam> params = call.Has("values") ? ListParams(call, id) : std::vector<NamedParam>();
			for (const auto& [name, value] : call.in["values"].Members()) {
				const std::optional<ParamRef> param = FindParam(params, name, status);
				const std::optional<f64> number = param ? ReadValue(call, *param, value, status) : std::nullopt;
				if (!number)
					return status;
				turns.push_back({*param, params::Clamp(*call.session.GetControls().GetSpec(*param), *number)});
			}
			if (call.Has("enabled") || call.Has("name")) {
				call.GetDocument().Apply("Change Device", [&](Draft& draft) {
					if (call.Has("enabled"))
						edits::SetDevicesEnabled(draft, {id}, call.in["enabled"].AsBool());
					if (call.Has("name"))
						edits::SetDeviceName(draft, id, call.in["name"].AsString());
				});
			}
			if (!turns.empty() && !call.session.GetControls().Set(std::format("Change {}", GetDeviceTitle(*place.device)), turns))
				return Status::Error("a macro/modulator controls this parameter");
			return WriteDone(call);
		}

		Status RemoveDevice(Call& call) {
			Status status;
			const DevicePlace place = FindDevice(call, status);
			if (!place)
				return status;
			call.GetDocument().Apply("Delete Device", [&, id = place.device->id](Draft& draft) { edits::RemoveDevices(draft, {id}); });
			return WriteDone(call);
		}

		PluginInstance* FindPlugin(Call& call, Status& status) {
			const DevicePlace place = FindDevice(call, status);
			PluginInstance* plugin = place ? call.session.GetPlugins().Find(place.device->id) : nullptr;
			if (place && !plugin)
				status = Status::Error("not a plugin (or not loaded yet)");
			return plugin;
		}

		Status SaveState(Call& call) {
			Status status;
			PluginInstance* plugin = FindPlugin(call, status);
			if (!plugin)
				return status;
			const PluginState state = plugin->SaveState();
			if (state.data.empty())
				return Status::Error("the plugin returned no state");
			status = WriteFileAtomic(TextPath(call.in["path"].AsString()), {(const char*)state.data.data(), state.data.size()});
			if (!status)
				return status;
			call.out.BeginObject().Field("bytes", (u64)state.data.size()).EndObject();
			return {};
		}

		Status LoadState(Call& call) {
			Status status;
			const PluginInstance* plugin = FindPlugin(call, status);
			if (!plugin)
				return status;
			std::string bytes;
			if (status = ReadFile(TextPath(call.in["path"].AsString()), bytes); !status)
				return status;
			if (bytes.empty())
				return Status::Error("the file is empty");
			auto state = std::make_shared<PluginState>();
			state->data.assign(bytes.begin(), bytes.end());
			call.GetDocument().Apply("Load State", [&](Draft& draft) {
				Plugin& stored = *draft.EditDevice({(u64)call.in["device"].AsInteger()})->GetPlugin();
				stored.state = std::make_shared<PluginStateCell>(PluginStateCell{state});
				stored.values.clear();
			});
			return WriteDone(call);
		}

		Status GetAutomation(Call& call) {
			Status status;
			const OwnerID owner = FindOwner(call, status);
			const std::optional<ParamRef> param = status ? FindParam(ListParams(call, owner), call.in["parameter"].AsString(), status) : std::nullopt;
			if (!param)
				return status;
			call.out.BeginObject().Key("points").BeginArray();
			if (const Curve* curve = edits::FindCurve(call.Get(), *param)) {
				for (const CurvePoint& point : curve->points)
					call.out.BeginObject().Field("beat", point.beat).Field("value", point.value).Field("tension", point.tension).EndObject();
			}
			call.out.EndArray().EndObject();
			return {};
		}

		Status SetAutomation(Call& call) {
			Status status;
			const OwnerID owner = FindOwner(call, status);
			const std::optional<ParamRef> param = status ? FindParam(ListParams(call, owner), call.in["parameter"].AsString(), status) : std::nullopt;
			if (!param)
				return status;
			if (!edits::CanAutomate(call.Get(), *param))
				return Status::Error(std::format("{} can't be automated", call.session.GetControls().GetName(*param)));
			const ParamSpec spec = *call.session.GetControls().GetSpec(*param);
			std::vector<CurvePoint> points;
			for (const JSONValue& item : call.in["points"].Items()) {
				const std::optional<f64> value = ReadValue(call, *param, item["value"], status);
				if (!value)
					return status;
				points.push_back({{}, ReadBeat(item["beat"]), params::Clamp(spec, *value), item["tension"].AsFloat()});
			}
			call.GetDocument().Apply("Change Automation", [&](Draft& draft) {
				edits::ClearCurve(draft, *param);
				for (const CurvePoint& point : points)
					edits::AddPoint(draft, *param, point.beat, point.value, point.tension);
			});
			return WriteDone(call);
		}

		Status StartExport(Call& call) {
			Exporter::Settings settings;
			settings.path = MakeAbsolute(TextPath(call.in["path"].AsString()));
			settings.start = ReadBeat(call.in["start"]);
			settings.end = ReadBeat(call.in["end"], edits::GetContentEnd(call.Get()));
			settings.tail = std::clamp(call.in["tail"].AsNumber(), 0.0, kLongestTail);
			settings.sampleRate = call.in["sampleRate"].AsNumber();
			if (settings.sampleRate != 0.0 && (settings.sampleRate < kLowestRate || settings.sampleRate > kHighestRate))
				return Refuse(call, std::format("\"sampleRate\" must be {} to {}", kLowestRate, kHighestRate));
			const i64 bits = call.in["bits"].AsInteger(24);
			if (bits != 16 && bits != 24 && bits != 32)
				return Status::Error("\"bits\" must be 16/24/32");
			settings.format = bits == 16 ? WaveFormat::PCM16 : bits == 24 ? WaveFormat::PCM24 : WaveFormat::Float32;
			settings.dither = call.in["dither"].AsBool(true);
			if (settings.end <= settings.start)
				return Status::Error("nothing to export");
			const Status status = call.session.StartExport(std::move(settings));
			return status ? WriteDone(call) : status;
		}

		Status GetExportStatus(Call& call) {
			call.out.BeginObject().Field("running", call.session.IsExporting());
			if (call.session.IsExporting()) {
				call.out.Field("progress", call.session.GetExportProgress());
			} else if (const std::optional<Session::ExportResult>& last = call.session.GetLastExport()) {
				call.out.Field("ok", last->status.ok).Field("path", PathText(last->path)).Field("seconds", last->seconds).Field("peak", last->peak).Field("loudness", last->loudness);
				if (!last->status)
					call.out.Field("error", last->status.message.empty() ? "canceled" : last->status.message);
				if (last->track)
					call.out.Field("track", last->track.value);
			}
			call.out.EndObject();
			return {};
		}
	}

	const std::vector<ControlCommands::Method>& ControlCommands::GetMethods() {
		static const Argument kTrack = {"track", "", "number/name (\"Master\" for the master)", true};
		static const Argument kClip = {"clip", "integer", "number", true};
		static const Argument kDevice = {"device", "integer", "number", true};
		static const Argument kOwner = {"owner", "", "number of a track/chain/device (or a track's name)", true};
		static const Argument kNotes = {"notes", "array", "list of {start, length, pitch, velocity} (beats from the start of the clip's content, MIDI numbers)", false, {{"start", "number", "default: 0"}, {"length", "number", "default: 1"}, {"pitch", "integer", "default: 60"}, {"velocity", "integer", "default: 100"}}};
		static const Argument kDiscard = {"discard", "boolean", "true to discard unsaved changes"};
		static const std::vector<Method> kMethods = {
			{"rpc.methods", "Lists methods + arguments", {}, ListMethods},
			{"app.info", "State of the app + the open project (\"loading\" while plugins/files load)", {}, GetInfo},
			{"app.commands", "Lists commands of menus/shortcuts", {}, ListCommands},
			{"app.run", "Runs a command of a menu/shortcut", {{"command", "string", "id from app.commands", true}}, RunCommand},

			{"project.get", "Returns tracks with devices + clips. Numbers are valid until another project is opened", {}, GetProject},
			{"project.new", "Starts an empty project", {kDiscard}, NewProject},
			{"project.open", "Opens a project file", {{"path", "string", ".msdaw file", true}, kDiscard}, OpenProject},
			{"project.save", "Saves the project", {{"path", "string", "new file (default: current file)"}}, SaveProject},
			{"project.undo", "Undoes the last change", {}, Undo},
			{"project.redo", "Redoes the last undone change", {}, Redo},

			{"transport.play", "Plays from the marker", {{"beat", "number", "moves the marker there"}}, Play},
			{"transport.pause", "Pauses + returns to the marker", {}, Pause},
			{"transport.stop", "Stops + returns to the start", {}, Stop},
			{"transport.seek", "Moves the marker + the playhead to a beat", {{"beat", "number", "", true}}, Seek},
			{"transport.loop", "Sets the loop", {{"start", "number", "beat"}, {"end", "number", "beat"}, {"enabled", "boolean", "default: true"}}, SetLoop},
			{"transport.tempo", "Sets tempo/time signature", {{"bpm", "number", "20 to 300"}, {"numerator", "integer", "beats per bar"}, {"denominator", "integer", "note value of a beat"}}, SetTempo},

			{"track.add", "Adds a track", {{"name", "string", ""}, {"after", "", "track above it (default: last)"}}, AddTrack},
			{"track.set", "Changes a track", {kTrack, {"name", "string", ""}, {"color", "string", "\"#rrggbb\""}, {"volumeDb", "number", "-60 to 6"}, {"pan", "number", "-1 to 1"}, {"mute", "boolean", ""}, {"solo", "boolean", ""}}, SetTrack},
			{"track.remove", "Deletes a track + its content", {kTrack}, RemoveTrack},
			{"track.render", "Renders a track to audio on a new track below it (see export.status)", {kTrack, {"start", "number", "beat"}, {"end", "number", "beat"}}, RenderTrack},

			{"clip.get", "Returns a clip + notes", {kClip}, GetClip},
			{"clip.addNotes", "Adds a MIDI clip (cuts clips below it)", {kTrack, {"start", "number", "beat", true}, {"length", "number", "beats", true}, kNotes, {"name", "string", ""}}, AddNotes},
			{"clip.addFile", "Adds a clip for a sound file", {kTrack, {"start", "number", "beat", true}, {"path", "string", "WAV/AIFF/FLAC/MP3/OGG", true}}, AddFile},
			{"clip.set", "Changes a clip (last 5 only for audio clips)", {kClip, {"track", "", "moves the clip to this track"}, {"start", "number", "beat"}, {"length", "number", "beats"}, {"name", "string", ""}, {"enabled", "boolean", ""}, {"warp", "boolean", "follow the tempo"}, {"semitones", "number", ""}, {"cents", "number", ""}, {"gainDb", "number", ""}, {"fadeIn", "number", "beats"}, {"fadeOut", "number", "beats"}}, SetClip},
			{"clip.setNotes", "Replaces the notes of a MIDI clip + linked clips", {kClip, {"notes", "array", kNotes.description, true, kNotes.fields}}, SetNotes},
			{"clip.remove", "Deletes a clip", {kClip}, RemoveClip},

			{"device.types", "Lists built-in devices", {}, ListDeviceTypes},
			{"plugin.list", "Lists plugins found by the last scan", {}, ListPlugins},
			{"device.add", "Adds a device to a track/chain", {kOwner, {"type", "string", "id from device.types"}, {"plugin", "string", "name/path from plugin.list"}, {"index", "integer", "position, 0 = first (default: last)"}}, AddDevice},
			{"device.get", "Returns a device + parameters", {kDevice, {"filter", "string", "only parameters with these words in the name"}}, GetDevice},
			{"device.set", "Sets parameters (1 undo step)", {kDevice, {"values", "object", "name or \"#key\" -> number or text like \"-6 dB\""}, {"enabled", "boolean", ""}, {"name", "string", ""}}, SetDevice},
			{"device.remove", "Deletes a device", {kDevice}, RemoveDevice},
			{"device.saveState", "Writes a plugin's state to a file", {kDevice, {"path", "string", "", true}}, SaveState},
			{"device.loadState", "Loads a plugin's state from a file", {kDevice, {"path", "string", "", true}}, LoadState},

			{"automation.get", "Returns automation points of a parameter", {kOwner, {"parameter", "string", "name", true}}, GetAutomation},
			{"automation.set", "Replaces automation points of a parameter (empty list to remove)", {kOwner, {"parameter", "string", "name", true}, {"points", "array", "list of {beat, value, tension} (tension bends the line to the next point, -0.99 to 0.99)", true, {{"beat", "number", "default: 0"}, {"value", "", "number or text like \"-6 dB\"", true}, {"tension", "number", "default: 0"}}}}, SetAutomation},

			{"export.start", "Renders to a WAV file (no playback meanwhile)", {{"path", "string", "", true}, {"start", "number", "beat"}, {"end", "number", "beat (default: end of the song)"}, {"tail", "number", "max seconds of tail after the end"}, {"bits", "integer", "16, 24 or 32"}, {"sampleRate", "number", "default: rate of the sound device"}, {"dither", "boolean", "only for 16 bits (default: true)"}}, StartExport},
			{"export.status", "Returns progress of an export (or the last result)", {}, GetExportStatus},
		};
		return kMethods;
	}

	namespace {
		bool Fits(const JSONValue& value, std::string_view type) {
			if (type == "string")
				return value.IsString();
			if (type == "number")
				return value.IsNumber();
			if (type == "integer")
				return value.IsNumber() && value.AsNumber() == std::floor(value.AsNumber());
			if (type == "boolean")
				return value.GetKind() == JSONValue::Kind::Bool;
			if (type == "array")
				return value.IsArray();
			if (type == "object")
				return value.IsObject();
			return true;
		}

		std::string Check(const std::vector<ControlCommands::Argument>& arguments, const JSONValue& in) {
			if (!in.IsObject())
				return "must be an object";
			for (const ControlCommands::Argument& argument : arguments) {
				const JSONValue& value = in[argument.name];
				if (value.GetKind() == JSONValue::Kind::Null) {
					if (argument.required)
						return std::format("needs \"{}\"", argument.name);
					continue;
				}
				if (!Fits(value, argument.type))
					return std::format("needs \"{}\" as {}", argument.name, argument.type);
				for (usize i = 0; !argument.fields.empty() && i < value.Items().size(); ++i) {
					if (const std::string wrong = Check(argument.fields, value.Items()[i]); !wrong.empty())
						return std::format("{}[{}] {}", argument.name, i, wrong);
				}
			}
			for (const JSONValue::Member& member : in.Members()) {
				if (std::ranges::none_of(arguments, [&](const ControlCommands::Argument& argument) { return member.first == argument.name; }))
					return std::format("has no \"{}\"", member.first);
			}
			return {};
		}

		JSONWriter& BeginAnswer(JSONWriter& out, const JSONValue& id) {
			out.BeginObject().Field("jsonrpc", "2.0").Key("id");
			if (id.IsNumber())
				return out.Value(id.AsNumber());
			return id.IsString() ? out.Value(id.AsString()) : out.Raw("null");
		}

		std::string MakeError(const JSONValue& id, i32 code, std::string_view message) {
			JSONWriter out(true);
			BeginAnswer(out, id).Key("error").BeginObject().Field("code", code).Field("message", message).EndObject().EndObject();
			return out.TakeText();
		}
	}

	std::optional<std::string> ControlCommands::Answer(const std::string& message) {
		JSONValue request;
		if (const Status status = JSONValue::Parse(message, request); !status)
			return MakeError({}, -32700, status.message);
		const JSONValue& id = request["id"];
		if (!request.IsObject() || !request["method"].IsString())
			return MakeError(id, -32600, "the request has no \"method\"");
		const std::string& name = request["method"].AsString();
		const std::vector<Method>& methods = GetMethods();
		const auto method = std::ranges::find_if(methods, [&](const Method& known) { return name == known.name; });
		if (method == methods.end())
			return MakeError(id, -32601, std::format("no method \"{}\" (see rpc.methods)", name));
		// some clients send [] for nothing
		JSONValue none;
		JSONValue::Parse("{}", none);
		const bool isEmpty = request["params"].GetKind() == JSONValue::Kind::Null || (request["params"].IsArray() && request["params"].Items().empty());
		const JSONValue& params = isEmpty ? none : request["params"];
		if (const std::string wrong = Check(method->arguments, params); !wrong.empty())
			return MakeError(id, -32602, params.IsObject() ? std::format("{} {}", name, wrong) : "\"params\" " + wrong);

		JSONWriter result(true);
		Call call = {mSession, mHooks, params, result, mAgain};
		const Status status = method->run(call);
		mAgain = call.waits;
		if (call.waits)
			return std::nullopt;
		if (id.GetKind() == JSONValue::Kind::Null)
			return std::string();
		if (!status)
			return MakeError(id, call.invalid ? -32602 : -32000, status.message);
		JSONWriter out(true);
		BeginAnswer(out, id).Key("result").Raw(result.GetText()).EndObject();
		return out.TakeText();
	}
}
