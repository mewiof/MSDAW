#include "Format/ProjectFile.h"

#include "Base/JSON.h"
#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Format/FormatShared.h"

#include <unordered_set>

namespace daw {
	class ProjectWriter {
	public:
		ProjectWriter(const Project& project, const ProjectView& view, const std::filesystem::path& folder) : mProject(project), mView(view), mFolder(folder) {}

		std::string Run() {
			mOut.BeginObject();
			mOut.Field("format", format::kProjectMark);
			mOut.Field("version", format::kProjectVersion);
			mOut.Field("bpm", mProject.bpm);
			mOut.Key("signature").BeginArray(true).Value(mProject.signature.numerator).Value(mProject.signature.denominator).EndArray();
			mOut.Key("master");
			WriteTrack(*mProject.master);
			mOut.Key("tracks").BeginArray();
			for (const Ref<Track>& track : mProject.tracks)
				WriteTrack(*track);
			mOut.EndArray();
			WriteSequences();
			WriteView();
			mOut.EndObject();
			return mOut.TakeText() + "\n";
		}
	private:
		void WriteColor(Color color) {
			if (color)
				mOut.Field("color", GetColorText(color));
		}

		void WriteName(const std::string& name) {
			if (!name.empty())
				mOut.Field("name", name);
		}

		void WriteMixer(const Mixer& mixer) {
			mOut.Field("volume", mixer.volumeDb);
			mOut.Field("pan", mixer.pan);
			if (mixer.mute)
				mOut.Field("mute", true);
			if (mixer.solo)
				mOut.Field("solo", true);
		}

		void WriteCurves(const char* key, const std::vector<Ref<Curve>>& curves, OwnerID owner, bool numbered) {
			if (curves.empty())
				return;
			mOut.Key(key).BeginArray();
			for (const Ref<Curve>& curve : curves) {
				mOut.BeginObject();
				mOut.Field("param", format::GetSaveName(mProject, {owner, curve->key, curve->name}));
				if (numbered)
					mOut.Field("key", curve->key);
				mOut.Key("points").BeginArray(true);
				for (const CurvePoint& point : curve->points) {
					mOut.BeginArray().Value(point.beat).Value(point.value);
					if (point.tension != 0.0f)
						mOut.Value(point.tension);
					mOut.EndArray();
				}
				mOut.EndArray();
				mOut.EndObject();
			}
			mOut.EndArray();
		}

		void WriteParam(const ParamRef& param) {
			mOut.Field("owner", param.owner.value);
			mOut.Field("param", format::GetSaveName(mProject, param));
			const DevicePlace place = find::DeviceByID(mProject, {param.owner.value});
			if (place && place.device->GetPlugin() && param.key != kUnresolvedParam)
				mOut.Field("key", param.key);
		}

		void WriteTrack(const Track& track) {
			mOut.BeginObject();
			mOut.Field("id", track.id.value);
			if (track.IsGroup())
				mOut.Field("group", true);
			WriteName(track.name);
			WriteColor(track.color);
			WriteMixer(track.mixer);
			WriteTrackView(track.id);
			WriteCurves("automation", track.curves, track.id, false);
			WriteCurves("unresolved", track.unresolved, {}, false);
			WriteDevices(track.devices);
			if (!track.clips.empty()) {
				mOut.Key("clips").BeginArray();
				for (const Ref<Clip>& clip : track.clips)
					WriteClip(*clip);
				mOut.EndArray();
			}
			if (track.IsGroup()) {
				mOut.Key("tracks").BeginArray();
				for (const Ref<Track>& child : track.children)
					WriteTrack(*child);
				mOut.EndArray();
			}
			mOut.EndObject();
		}

		void WriteTrackView(TrackID id) {
			const auto found = mView.tracks.find(id);
			if (found == mView.tracks.end())
				return;
			const TrackView& view = found->second;
			if (!view.folded && view.height == 0.0f && !view.automation && !view.shown.owner)
				return;
			mOut.Key("view").BeginObject();
			if (view.folded)
				mOut.Field("folded", true);
			if (view.height != 0.0f)
				mOut.Field("height", view.height);
			if (view.automation)
				mOut.Field("automation", true);
			if (find::TrackOfOwner(mProject, view.shown.owner)) {
				mOut.Key("shown").BeginObject();
				WriteParam(view.shown);
				mOut.EndObject();
			}
			mOut.EndObject();
		}

		void WriteGrid(const GridSetting& grid) {
			mOut.Key("grid").BeginArray(true).Value(grid.numerator).Value(grid.denominator).Value(grid.automatic).EndArray();
		}

		void WriteClip(const Clip& clip) {
			mOut.BeginObject();
			WriteName(clip.name);
			mOut.Field("start", clip.start);
			if (!clip.enabled)
				mOut.Field("enabled", false);
			if (const auto found = mView.clipGrids.find(clip.id); found != mView.clipGrids.end())
				WriteGrid(found->second);
			if (const MIDIClip* midi = clip.GetMIDI()) {
				mOut.Field("sequence", midi->sequence.value);
				mOut.Field("length", midi->length);
				mOut.Field("offset", midi->offset);
				mUsedSequences.insert(midi->sequence);
			} else {
				WriteAudio(*clip.GetAudio());
			}
			mOut.EndObject();
		}

		void WriteAudio(const AudioClip& audio) {
			mOut.Field("file", audio.path);
			const std::filesystem::path path = TextPath(audio.path);
			const std::filesystem::path relative = mFolder.empty() || path.root_name() != mFolder.root_name() ? std::filesystem::path() : path.lexically_relative(mFolder);
			if (!relative.empty())
				mOut.Field("relative", format::PortablePath(PathText(relative)));
			mOut.Field("length", audio.length);
			mOut.Field("offset", audio.offset);
			mOut.Field("fileLength", audio.fileLength);
			if (audio.reversed)
				mOut.Field("reversed", true);
			if (audio.gainDb != 0.0f)
				mOut.Field("gain", audio.gainDb);
			if (audio.semitones != 0.0)
				mOut.Field("semitones", audio.semitones);
			if (audio.cents != 0.0)
				mOut.Field("cents", audio.cents);
			if (audio.fadeIn != 0.0)
				mOut.Field("fadeIn", audio.fadeIn);
			if (audio.fadeOut != 0.0)
				mOut.Field("fadeOut", audio.fadeOut);
			if (audio.warp == Warp())
				return;
			mOut.Key("warp").BeginObject();
			mOut.Field("enabled", audio.warp.enabled);
			mOut.Field("mode", (u32)audio.warp.mode);
			mOut.Field("bpm", audio.warp.bpm);
			mOut.Field("envelope", audio.warp.envelope);
			mOut.Field("grainMs", audio.warp.grainMs);
			mOut.Field("fluctuation", audio.warp.fluctuation);
			mOut.Field("formants", audio.warp.formants);
			mOut.EndObject();
		}

		void WriteSequences() {
			mOut.Key("sequences").BeginArray();
			for (const Ref<Sequence>& sequence : mProject.sequences) {
				if (!mUsedSequences.contains(sequence->id))
					continue;
				mOut.BeginObject();
				mOut.Field("id", sequence->id.value);
				mOut.Key("notes").BeginArray(true);
				for (const Note& note : sequence->notes)
					mOut.BeginArray().Value(note.start).Value(note.duration).Value((u32)note.pitch).Value((u32)note.velocity).EndArray();
				mOut.EndArray();
				mOut.EndObject();
			}
			mOut.EndArray();
		}

		void WriteDevices(const std::vector<Ref<Device>>& devices) {
			if (devices.empty())
				return;
			mOut.Key("devices").BeginArray();
			for (const Ref<Device>& device : devices)
				WriteDevice(*device);
			mOut.EndArray();
		}

		void WriteDevice(const Device& device) {
			mOut.BeginObject();
			mOut.Field("id", device.id.value);
			if (!device.type.empty())
				mOut.Field("type", device.type);
			WriteName(device.name);
			if (!device.enabled)
				mOut.Field("enabled", false);
			if (const auto found = mView.devices.find(device.id); found != mView.devices.end() && !found->second.settings.empty()) {
				mOut.Key("view").BeginObject();
				for (const auto& [name, value] : found->second.settings)
					mOut.Field(name, value);
				mOut.EndObject();
			}
			if (const DeviceType* type = FindDeviceType(device.type); type && !type->params.empty()) {
				mOut.Key("values").BeginObject();
				for (const ParamSpec& spec : type->params)
					mOut.Field(spec.id, device.values[spec.key]);
				mOut.EndObject();
			}
			WriteCurves("automation", device.curves, device.id, device.GetPlugin() != nullptr);
			if (const Plugin* plugin = device.GetPlugin())
				WritePlugin(*plugin);
			else if (const Rack* rack = device.GetRack())
				WriteRack(*rack);
			else if (const Modulator* modulator = device.GetModulator())
				WriteModulator(*modulator);
			if (const Sidechain* sidechain = device.GetSidechain(); sidechain && (sidechain->source || !sidechain->sourceName.empty()))
				mOut.Field("source", sidechain->source.value).Field("sourceName", sidechain->sourceName);
			mOut.EndObject();
		}

		void WritePlugin(const Plugin& plugin) {
			mOut.Key("plugin").BeginObject();
			mOut.Field("format", plugin.ref.format == PluginFormat::VST2 ? "VST2" : "VST3");
			mOut.Field("path", plugin.ref.path);
			if (!plugin.ref.classID.empty())
				mOut.Field("class", plugin.ref.classID);
			WriteName(plugin.ref.name);
			if (plugin.ref.instrument)
				mOut.Field("instrument", true);
			if (plugin.scaling != EditorScaling::Default)
				mOut.Field("scaling", plugin.scaling == EditorScaling::Native ? "native" : "scaled");
			if (plugin.makesNotes)
				mOut.Field("makesNotes", true);
			if (!plugin.panel.empty()) {
				mOut.Key("panel").BeginArray(true);
				for (const ParamKey key : plugin.panel)
					mOut.Value(key);
				mOut.EndArray();
			}
			if (!plugin.values.empty()) {
				mOut.Key("values").BeginArray(true);
				for (const PluginParamValue& value : plugin.values)
					mOut.BeginArray().Value(value.key).Value(value.value).EndArray();
				mOut.EndArray();
			}
			if (!plugin.legacyPanel.empty()) {
				mOut.Key("legacyPanel").BeginArray(true);
				for (const u32 index : plugin.legacyPanel)
					mOut.Value(index);
				mOut.EndArray();
			}
			if (!plugin.legacyValues.empty()) {
				mOut.Key("legacyValues").BeginArray(true);
				for (const auto& [index, value] : plugin.legacyValues)
					mOut.BeginArray().Value(index).Value(value).EndArray();
				mOut.EndArray();
			}
			if (const Ref<PluginState>& state = plugin.state->latest) {
				if (state->program)
					mOut.Field("program", true);
				if (!state->data.empty())
					mOut.Field("state", EncodeBase64(state->data));
				if (!state->controller.empty())
					mOut.Field("controllerState", EncodeBase64(state->controller));
			}
			mOut.EndObject();
		}

		void WriteRack(const Rack& rack) {
			mOut.Key("rack").BeginObject();
			WriteColor(rack.color);
			mOut.Field("macroCount", rack.macroCount);
			mOut.Key("macros").BeginArray();
			for (u32 i = 0; i < kMacroCount; ++i) {
				const Macro& macro = rack.macros[i];
				if (macro == Macro())
					continue;
				mOut.BeginObject();
				mOut.Field("index", i);
				if (!macro.title.empty())
					mOut.Field("title", macro.title);
				WriteColor(macro.color);
				mOut.EndObject();
			}
			mOut.EndArray();
			mOut.Key("mappings").BeginArray();
			for (const Mapping& mapping : rack.mappings) {
				mOut.BeginObject();
				mOut.Field("macro", mapping.macro);
				WriteParam(mapping.target);
				mOut.Field("minimum", mapping.minimum);
				mOut.Field("maximum", mapping.maximum);
				mOut.EndObject();
			}
			mOut.EndArray();
			mOut.Key("chains").BeginArray();
			for (const Ref<Chain>& chain : rack.chains) {
				mOut.BeginObject();
				mOut.Field("id", chain->id.value);
				WriteName(chain->name);
				WriteColor(chain->color);
				WriteMixer(chain->mixer);
				WriteCurves("automation", chain->curves, chain->id, false);
				WriteDevices(chain->devices);
				mOut.EndObject();
			}
			mOut.EndArray();
			mOut.EndObject();
		}

		void WriteModulator(const Modulator& modulator) {
			mOut.Field("seed", modulator.seed);
			mOut.Key("lanes").BeginArray();
			for (const ModulatorLane& lane : modulator.lanes) {
				mOut.BeginObject();
				mOut.Key("levels").BeginArray(true);
				for (const f32 level : lane.levels)
					mOut.Value(level);
				mOut.EndArray();
				mOut.Key("heights").BeginArray(true);
				for (const f32 height : lane.heights)
					mOut.Value(height);
				mOut.EndArray();
				mOut.Key("curves").BeginArray(true);
				for (const u8 curve : lane.curves)
					mOut.Value((u32)curve);
				mOut.EndArray();
				mOut.EndObject();
			}
			mOut.EndArray();
			mOut.Key("targets").BeginArray();
			for (const ModulatorTarget& target : modulator.targets) {
				mOut.BeginObject();
				WriteParam(target.param);
				mOut.Field("minimum", target.minimum);
				mOut.Field("maximum", target.maximum);
				if (!target.enabled)
					mOut.Field("enabled", false);
				mOut.EndObject();
			}
			mOut.EndArray();
		}

		void WriteView() {
			mOut.Key("view").BeginObject();
			mOut.Field("pixelsPerBeat", mView.pixelsPerBeat);
			mOut.Field("scrollBeat", mView.scrollBeat);
			mOut.Field("scrollY", mView.scrollY);
			WriteGrid(mView.grid);
			mOut.Key("selection").BeginArray(true).Value(mView.selectionStart).Value(mView.selectionEnd).EndArray();
			mOut.Field("loopEnabled", mView.loopEnabled);
			mOut.Key("loop").BeginArray(true).Value(mView.loopStart).Value(mView.loopEnd).EndArray();
			mOut.EndObject();
		}

		const Project& mProject;
		const ProjectView& mView;
		const std::filesystem::path& mFolder;
		JSONWriter mOut;
		std::unordered_set<SequenceID> mUsedSequences;
	};

	std::string WriteProject(const Project& project, const ProjectView& view, const std::filesystem::path& folder) {
		return ProjectWriter(project, view, folder).Run();
	}
}
