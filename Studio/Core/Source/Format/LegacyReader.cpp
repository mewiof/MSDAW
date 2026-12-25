#include "Format/ProjectFile.h"

#include "Base/Text.h"
#include "Devices/DeviceParams.h"
#include "Devices/DeviceTypes.h"
#include "Edit/ClipEdits.h"
#include "Format/FormatShared.h"
#include "Format/LegacyNames.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <unordered_map>

namespace daw {
	namespace {
		class Line {
		public:
			Line() = default;
			explicit Line(std::string_view text) : mRest(text) { mWord = TakeWord(); }

			std::string_view GetWord() const { return mWord; }

			f64 Number(f64 fallback = 0.0) { return TryNumber().value_or(fallback); }

			std::optional<f64> TryNumber() {
				const std::string_view before = mRest;
				const std::string_view word = TakeWord();
				f64 value = 0.0;
				if (word.empty() || std::from_chars(word.data(), word.data() + word.size(), value).ec != std::errc() || !std::isfinite(value)) {
					mRest = before;
					return {};
				}
				return value;
			}

			u32 Whole(u32 fallback = 0) { return (u32)std::clamp(Number(fallback), 0.0, 4294967295.0); }
			bool Switch() { return Number() != 0.0; }

			std::string Quoted() {
				const usize first = mRest.find('"');
				const usize last = first == std::string_view::npos ? first : mRest.find('"', first + 1);
				if (last == std::string_view::npos)
					return {};
				const std::string_view name = mRest.substr(first + 1, last - first - 1);
				mRest.remove_prefix(last + 1);
				return Clean(name);
			}

			// quotes inside a name aren't escaped
			std::string Name() {
				const usize first = mRest.find('"');
				const usize last = mRest.rfind('"');
				return first == last ? std::string() : Clean(mRest.substr(first + 1, last - first - 1));
			}

			std::string_view Rest() const { return Trim(mRest); }
		private:
			std::string_view TakeWord() {
				mRest = mRest.substr(std::min(mRest.find_first_not_of(" \t"), mRest.size()));
				const std::string_view word = mRest.substr(0, mRest.find_first_of(" \t"));
				mRest.remove_prefix(word.size());
				return word;
			}

			// some paths are in the system code page
			static std::string Clean(std::string_view text) { return CleanText(text); }

			std::string_view mWord;
			std::string_view mRest;
		};
	}

	class LegacyReader {
	public:
		LegacyReader(std::string_view text, const std::filesystem::path& folder, ProjectFile& out) : mText(text), mSamples(folder), mOut(out) {}

		Status Run() {
			Line line;
			if (!Next(line) || line.GetWord() != "PROJECT_BEGIN")
				return Status::Error("Not an MSDAW project");
			auto project = std::make_shared<Project>(*MakeProject());
			ProjectView& view = mOut.view;
			view.grid.automatic = false;
			f64 scrollX = 0.0;
			while (Next(line) && line.GetWord() != "PROJECT_END") {
				const std::string_view word = line.GetWord();
				if (word == "BPM") {
					project->bpm = mBPM = params::Clamp(GetMixerSpec(MixerParam::BPM), line.Number(120.0));
				} else if (word == "LOOP_EN") {
					view.loopEnabled = line.Switch();
				} else if (word == "LOOP_START_BEAT") {
					view.loopStart = format::LimitTime(line.Number());
				} else if (word == "LOOP_END_BEAT") {
					view.loopEnd = format::LimitTime(line.Number());
				} else if (word == "VIEW_PPB") {
					view.pixelsPerBeat = std::clamp(line.Number(60.0), 1.0, 100000.0);
				} else if (word == "VIEW_SEL_START") {
					view.selectionStart = format::LimitTime(line.Number());
				} else if (word == "VIEW_SEL_END") {
					view.selectionEnd = format::LimitTime(line.Number());
				} else if (word == "VIEW_SCROLL_X") {
					scrollX = std::max(line.Number(), 0.0);
				} else if (word == "VIEW_SCROLL_Y") {
					view.scrollY = std::max(line.Number(), 0.0);
				} else if (word == "VIEW_GRID_NUM") {
					view.grid.numerator = std::clamp(line.Whole(1), 1u, format::kFinestGrid);
				} else if (word == "VIEW_GRID_DEN") {
					view.grid.denominator = std::clamp(line.Whole(4), 1u, format::kFinestGrid);
				} else if (word == "VIEW_GRID_AUTO") {
					view.grid.automatic = line.Switch();
				} else if (word == "TRACK_BEGIN") {
					ReadTrack(mTracks.emplace_back());
				} else if (word == "PARENT_IDX" && !mTracks.empty()) {
					mTracks.back().parent = (i64)line.Number(-1.0);
				} else if (word == "MASTER_BEGIN") {
					LoadedTrack master;
					if (!Next(line) || line.GetWord() != "TRACK_BEGIN")
						continue;
					ReadTrack(master);
					master.track->kind = TrackKind::Master;
					master.track->name = "Master";
					master.track->clips.clear();
					project->master = master.track;
				}
			}
			view.scrollBeat = format::LimitTime(scrollX / view.pixelsPerBeat);
			view.selectionEnd = std::max(view.selectionEnd, view.selectionStart);
			view.loopEnd = std::max(view.loopEnd, view.loopStart);
			// before BuildTree (positions refer to the saved order)
			FindTargets();
			BuildTree(*project);
			for (const auto& [id, sequence] : mSequences)
				project->sequences.push_back(sequence);
			project->sequences.insert(project->sequences.end(), mUnlinked.begin(), mUnlinked.end());
			std::sort(project->sequences.begin(), project->sequences.end(), [](const Ref<Sequence>& a, const Ref<Sequence>& b) { return a->id < b->id; });

			Draft draft(std::move(project));
			Link(draft);
			mOut.project = draft.Finish();
			mOut.legacy = true;
			return {};
		}
	private:
		struct LoadedTrack {
			std::shared_ptr<Track> track = std::make_shared<Track>();
			i64 parent = -1;
			bool group = false;
		};

		struct Address {
			std::vector<u32> path;
			std::string name;
			f64 minimum = 0.0;
			f64 maximum = 1.0;
		};
		struct PendingMapping {
			DeviceID rack;
			u32 macro = 0;
			Address address;
		};
		struct PendingTarget {
			DeviceID modulator;
			u32 track = 0;
			Address address;
			bool enabled = true;
			OwnerID owner;
		};
		struct PendingSource {
			DeviceID device;
			u32 track = 0;
		};

		bool Next(Line& line) {
			if (mPosition >= mText.size())
				return false;
			const usize end = std::min(mText.find('\n', mPosition), mText.size());
			std::string_view text = mText.substr(mPosition, end - mPosition);
			if (text.ends_with('\r'))
				text.remove_suffix(1);
			mPosition = end + 1;
			line = Line(text);
			return true;
		}

		static Color UnpackColor(u32 value) {
			return value == 0 ? Color() : Color::RGB((u8)value, (u8)(value >> 8), (u8)(value >> 16));
		}

		static std::vector<u32> ParsePath(std::string_view text) {
			std::vector<u32> path;
			while (!text.empty()) {
				u32 index = 0;
				const std::from_chars_result result = std::from_chars(text.data(), text.data() + text.size(), index);
				if (result.ec != std::errc())
					return {};
				path.push_back(index);
				text.remove_prefix((usize)(result.ptr - text.data()));
				if (text.starts_with('.'))
					text.remove_prefix(1);
			}
			return path;
		}

		void ReadTrack(LoadedTrack& loaded) {
			Track& track = *loaded.track;
			track.id = TrackID::New();
			GridSetting grid;
			Line line;
			while (Next(line) && line.GetWord() != "TRACK_END") {
				const std::string_view word = line.GetWord();
				if (word == "ID") {
					mTracksByID[line.Whole()] = &track;
				} else if (word == "NAME") {
					track.name = line.Name();
				} else if (word == "COLOR") {
					track.color = UnpackColor(line.Whole());
				} else if (word == "VOL") {
					track.mixer.volumeDb = params::Clamp(GetMixerSpec(MixerParam::Volume), line.Number());
				} else if (word == "PAN") {
					track.mixer.pan = params::Clamp(GetMixerSpec(MixerParam::Pan), line.Number());
				} else if (word == "MUTE") {
					track.mixer.mute = line.Switch();
				} else if (word == "SOLO") {
					track.mixer.solo = line.Switch();
				} else if (word == "GROUP") {
					loaded.group = line.Switch();
				} else if (word == "COLLAPSED") {
					if (line.Switch())
						mOut.view.tracks[track.id].folded = true;
				} else if (word == "PROCESSOR") {
					ReadDevice(line, track.devices);
				} else if (word == "CLIP_GRID_NEXT") {
					grid.numerator = std::clamp(line.Whole(1), 1u, format::kFinestGrid);
					grid.denominator = std::clamp(line.Whole(4), 1u, format::kFinestGrid);
				} else if (word == "CLIP_BEGIN") {
					ReadClip(line, track, grid);
					grid = {};
				} else if (word == "AUTO_BEGIN") {
					ReadCurve(line, track);
				}
			}
			format::SortTrack(track);
		}

		void ReadCurve(Line& line, Track& track) {
			auto curve = std::make_shared<Curve>();
			curve->key = kUnresolvedParam;
			curve->name = line.Name();
			while (Next(line) && line.GetWord() != "AUTO_END") {
				if (line.GetWord() != "PT")
					continue;
				CurvePoint point;
				point.id = PointID::New();
				point.beat = format::LimitTime(line.Number());
				point.value = line.Number();
				point.tension = std::clamp((f32)line.Number(), -curves::kMaxTension, curves::kMaxTension);
				curve->points.push_back(point);
			}
			std::stable_sort(curve->points.begin(), curve->points.end(), [](const CurvePoint& a, const CurvePoint& b) { return a.beat < b.beat; });
			if (!curve->points.empty())
				track.unresolved.push_back(curve);
		}

		void BuildTree(Project& project) {
			std::vector<std::vector<usize>> children(mTracks.size());
			std::vector<usize> roots;
			for (usize i = 0; i < mTracks.size(); ++i) {
				const i64 parent = mTracks[i].parent;
				if (parent >= 0 && parent < (i64)i)
					children[(usize)parent].push_back(i);
				else
					roots.push_back(i);
			}
			const auto build = [&](const auto& self, usize index) -> Ref<Track> {
				const std::shared_ptr<Track>& track = mTracks[index].track;
				if (!mTracks[index].group && children[index].empty())
					return track;
				track->kind = TrackKind::Group;
				if (!track->clips.empty())
					track->children.push_back(SplitContent(*track));
				for (const usize child : children[index])
					track->children.push_back(self(self, child));
				return track;
			};
			for (const usize root : roots)
				project.tracks.push_back(build(build, root));
		}

		Ref<Track> SplitContent(Track& group) {
			auto content = std::make_shared<Track>();
			content->id = TrackID::New();
			content->name = group.name;
			content->color = group.color;
			content->clips = std::move(group.clips);
			group.clips.clear();
			const auto last = std::find_if(group.devices.rbegin(), group.devices.rend(), [](const Ref<Device>& device) { return device->GetPlugin() || device->GetRack(); });
			const bool notes = std::any_of(content->clips.begin(), content->clips.end(), [](const Ref<Clip>& clip) { return clip->GetMIDI() != nullptr; });
			if (notes && last != group.devices.rend()) {
				content->devices.assign(group.devices.begin(), last.base());
				group.devices.erase(group.devices.begin(), last.base());
				MoveCurves(group, *content);
			}
			mOut.warnings.push_back(std::format("Clips of group \"{}\" moved to a new track inside it", group.name));
			return content;
		}

		static void MoveCurves(Track& group, Track& content) {
			const auto unknown = [](DeviceID) { return nullptr; };
			std::vector<Ref<Curve>> staying;
			for (const Ref<Curve>& curve : group.unresolved) {
				const std::optional<ParamRef> here = FindParamByName(group, curve->name, unknown);
				const std::optional<ParamRef> there = FindParamByName(content, curve->name, unknown);
				// a name nobody has can be from a moved plugin
				const bool stays = here && (here->owner == OwnerID(group.id) || !there);
				(stays ? staying : content.unresolved).push_back(curve);
			}
			group.unresolved = std::move(staying);
		}

		void ReadClip(Line& line, Track& track, const GridSetting& grid) {
			const std::string_view kind = line.Rest();
			auto clip = std::make_shared<Clip>();
			clip->id = ClipID::New();
			f64 duration = 4.0;
			f64 offset = 0.0;
			u32 sequenceID = 0;
			std::vector<Note> notes;
			AudioClip audio;
			while (Next(line) && line.GetWord() != "CLIP_END") {
				const std::string_view word = line.GetWord();
				if (word == "CLIP_NAME")
					clip->name = line.Name();
				else if (word == "START")
					clip->start = format::LimitTime(line.Number());
				else if (word == "DUR")
					duration = format::LimitTime(line.Number(4.0));
				else if (word == "OFFSET")
					offset = format::LimitTime(line.Number());
				else if (word == "ENABLED")
					clip->enabled = line.Switch();
				else if (word == "SEQ")
					sequenceID = line.Whole();
				else if (word == "NOTE")
					ReadNote(line, notes);
				else if (word == "PATH")
					audio.path = mSamples.Find("", line.Name());
				else if (word == "WARP")
					audio.warp.enabled = line.Switch();
				else if (word == "WARP_MODE")
					audio.warp.mode = (WarpMode)std::min(line.Whole(), (u32)WarpMode::ComplexPro);
				else if (word == "SEG_BPM")
					audio.warp.bpm = line.Number(120.0);
				else if (word == "TRANSPOSE")
					audio.semitones = line.Number();
				else if (word == "TRANSPOSE_FINE")
					audio.cents = line.Number();
				else if (word == "GRAIN_MS")
					audio.warp.grainMs = (f32)line.Number(80.0);
				else if (word == "FLUX")
					audio.warp.fluctuation = (f32)line.Number();
				else if (word == "TRANSIENT_ENV")
					audio.warp.envelope = (f32)line.Number(0.5);
				else if (word == "FORMANTS")
					audio.warp.formants = (f32)line.Number(1.0);
				else if (word == "REVERSED")
					audio.reversed = line.Switch();
			}
			if (kind == "MIDI") {
				clip->content = MIDIClip{TakeSequence(sequenceID, std::move(notes)), std::max(duration, clips::kMinLength), offset};
				if (grid != GridSetting())
					mOut.view.clipGrids[clip->id] = grid;
			} else if (kind == "AUDIO") {
				edits::KeepInRange(audio);
				const f64 bpm = audio.warp.enabled ? audio.warp.bpm : mBPM;
				const f64 secondsPerBeat = 60.0 / bpm * (audio.IsStretched() ? 1.0 : audio.GetPitchRatio());
				audio.length = duration * secondsPerBeat;
				audio.offset = offset * secondsPerBeat;
				clip->content = std::move(audio);
			} else {
				return;
			}
			track.clips.push_back(clip);
		}

		static void ReadNote(Line& line, std::vector<Note>& notes) {
			Note note;
			note.pitch = (u8)std::min(line.Whole(60), 127u);
			note.velocity = (u8)std::clamp(line.Whole(100), 1u, 127u);
			note.start = line.Number();
			note.duration = line.Number(1.0);
			notes.push_back(format::CleanNote(note));
		}

		SequenceID TakeSequence(u32 id, std::vector<Note> notes) {
			if (const auto found = mSequences.find(id); id != 0 && found != mSequences.end())
				return found->second->id;
			auto sequence = std::make_shared<Sequence>();
			sequence->id = SequenceID::New();
			clips::SortNotes(notes);
			sequence->notes = std::move(notes);
			if (id != 0)
				mSequences[id] = sequence;
			else
				mUnlinked.push_back(sequence);
			return sequence->id;
		}

		void ReadDevice(Line& line, std::vector<Ref<Device>>& devices) {
			const std::string_view id = line.Rest();
			auto device = std::make_shared<Device>();
			device->id = DeviceID::New();
			if (id == "VST" || id == "VST3") {
				ReadPlugin(*device, id == "VST" ? PluginFormat::VST2 : PluginFormat::VST3);
			} else if (const DeviceType* type = FindDeviceType(id)) {
				const DeviceID fresh = device->id;
				*device = *MakeDevice(type->id);
				device->id = fresh;
				ReadBuiltIn(*device, *type);
			} else {
				mOut.warnings.push_back(std::format("Unknown device \"{}\" (skipped)", id));
				while (Next(line) && line.GetWord() != "PROCESSOR_END") {
				}
				return;
			}
			devices.push_back(device);
		}

		void ReadPlugin(Device& device, PluginFormat format) {
			Plugin& plugin = device.extra.emplace<Plugin>();
			plugin.ref.format = format;
			auto state = std::make_shared<PluginState>();
			std::vector<u32> panel;
			std::vector<std::pair<u32, f64>> values;
			Line line;
			while (Next(line) && line.GetWord() != "PROCESSOR_END") {
				const std::string_view word = line.GetWord();
				if (word == "PROC_SCALING") {
					plugin.scaling = (EditorScaling)std::min(line.Whole(), (u32)EditorScaling::Scaled);
				} else if (word == "PROC_PANEL") {
					while (const std::optional<f64> index = line.TryNumber())
						panel.push_back((u32)std::max(*index, 0.0));
				} else if (word == "PATH") {
					plugin.ref.path = line.Name();
				} else if (word == "CLASSID") {
					plugin.ref.classID = line.Name();
				} else if (word == "CHUNK" || word == "CHUNK_PROG") {
					state->program = word == "CHUNK_PROG";
					if (!DecodeBase64(line.Rest(), state->data)) {
						mOut.warnings.push_back(std::format("Settings of \"{}\" are damaged (using defaults)", plugin.ref.path));
						state->data.clear();
					}
				} else if (word == "CTRL_CHUNK") {
					if (!DecodeBase64(line.Rest(), state->controller))
						state->controller.clear();
				} else if (word == "P") {
					const u32 index = line.Whole();
					values.push_back({index, std::clamp(line.Number(), 0.0, 1.0)});
				}
			}
			plugin.ref.name = PathText(TextPath(plugin.ref.path).stem());
			if (!state->data.empty()) {
				plugin.state->latest = state;
				values.clear();
			}
			if (format == PluginFormat::VST3) {
				plugin.legacyPanel = std::move(panel);
				plugin.legacyValues = std::move(values);
				return;
			}
			plugin.panel.assign(panel.begin(), panel.end());
			for (const auto& [index, value] : values)
				plugin.values.push_back({index, value});
		}

		static Address ReadAddress(Line& line) {
			Address address;
			address.path = ParsePath(line.Quoted());
			address.name = line.Quoted();
			address.minimum = line.Number(0.0);
			address.maximum = line.Number(1.0);
			return address;
		}

		void ReadBuiltIn(Device& device, const DeviceType& type) {
			Rack* rack = device.GetRack();
			if (rack)
				rack->chains.clear();
			if (Modulator* modulator = device.GetModulator())
				modulator->seed = ++mModulators;
			const auto view = [&]() -> DeviceView& { return mOut.view.devices[device.id]; };
			Line line;
			while (Next(line) && line.GetWord() != "PROCESSOR_END") {
				const std::string_view word = line.GetWord();
				if (word == "P") {
					const std::string name = line.Quoted();
					if (const ParamSpec* spec = FindParam(type, name))
						device.values[spec->key] = params::Clamp(*spec, line.Number(spec->initial));
				} else if (word == "EQ_VIEW") {
					for (const char* setting : {"band", "set", "analyzer", "range"})
						view().Set(setting, line.Number());
				} else if (word == "EQ_OVERSAMPLE") {
					if (const ParamSpec* spec = FindParam(type, "Oversample"))
						device.values[spec->key] = line.Switch() ? 1.0 : 0.0;
				} else if (word == "ANALYZER_VIEW") {
					for (const char* setting : {"view", "channel", "trigger"})
						view().Set(setting, line.Number());
				} else if (word == "ANALYZER_SCALE") {
					for (const char* setting : {"tilt", "floor", "ceiling", "window", "hold"})
						view().Set(setting, line.Number());
				} else if (word == "SC_SOURCE") {
					mSources.push_back({device.id, line.Whole()});
				} else if (word == "SC_SOURCE_NAME") {
					if (Sidechain* sidechain = device.GetSidechain())
						sidechain->sourceName = line.Name();
				} else if (rack) {
					ReadRackLine(line, device, *rack);
				} else if (device.GetModulator()) {
					ReadModulatorLine(line, device);
				}
			}
			if (rack && rack->chains.empty())
				rack->chains.push_back(MakeChain("Chain"));
		}

		void ReadRackLine(Line& line, Device& device, Rack& rack) {
			const std::string_view word = line.GetWord();
			if (word == "RACK_NAME") {
				const std::string name = line.Name();
				if (name != FindDeviceType("Rack")->title)
					device.name = name;
			} else if (word == "RACK_COLOR") {
				rack.color = UnpackColor(line.Whole());
			} else if (word == "RACK_MACRO_COUNT") {
				rack.macroCount = std::clamp(line.Whole(rack.macroCount), 1u, kMacroCount);
			} else if (word == "RACK_VIEW") {
				for (const char* setting : {"macros", "chains", "devices", "chain"})
					mOut.view.devices[device.id].Set(setting, line.Number());
			} else if (word == "MACRO") {
				const u32 index = line.Whole(kMacroCount);
				if (index < kMacroCount) {
					rack.macros[index].title = line.Quoted();
					rack.macros[index].color = UnpackColor(line.Whole());
				}
			} else if (word == "MMAP") {
				const u32 index = line.Whole(kMacroCount);
				if (index < kMacroCount)
					mMappings.push_back({device.id, index, ReadAddress(line)});
			} else if (word == "CHAIN_BEGIN") {
				ReadChain(rack);
			}
		}

		void ReadChain(Rack& rack) {
			auto chain = std::make_shared<Chain>();
			chain->id = ChainID::New();
			chain->name = "Chain";
			Line line;
			while (Next(line) && line.GetWord() != "CHAIN_END") {
				const std::string_view word = line.GetWord();
				if (word == "CHAIN_ID")
					mChainsByID[line.Whole()] = chain->id;
				else if (word == "CHAIN_NAME")
					chain->name = line.Name();
				else if (word == "CHAIN_COLOR")
					chain->color = UnpackColor(line.Whole());
				else if (word == "CHAIN_MUTE")
					chain->mixer.mute = line.Switch();
				else if (word == "CHAIN_SOLO")
					chain->mixer.solo = line.Switch();
				else if (word == "CHAIN_VOL")
					chain->mixer.volumeDb = params::Clamp(GetMixerSpec(MixerParam::Volume), line.Number());
				else if (word == "CHAIN_PAN")
					chain->mixer.pan = params::Clamp(GetMixerSpec(MixerParam::Pan), line.Number());
				else if (word == "PROCESSOR")
					ReadDevice(line, chain->devices);
			}
			rack.chains.push_back(chain);
		}

		void ReadModulatorLine(Line& line, Device& device) {
			Modulator& modulator = *device.GetModulator();
			const std::string_view word = line.GetWord();
			if (word == "MOD_TARGET") {
				PendingTarget target;
				target.modulator = device.id;
				target.track = line.Whole();
				target.address = ReadAddress(line);
				target.enabled = line.Number(1.0) != 0.0;
				mTargets.push_back(std::move(target));
				return;
			}
			if (word != "MOD_LEVELS" && word != "MOD_HEIGHTS" && word != "MOD_CURVES")
				return;
			const u32 index = line.Whole(2);
			if (index >= modulator.lanes.size())
				return;
			ModulatorLane& lane = modulator.lanes[index];
			for (u32 step = 0; step < kModulatorSteps; ++step) {
				if (word == "MOD_LEVELS")
					lane.levels[step] = std::clamp((f32)line.Number(lane.levels[step]), 0.0f, 1.0f);
				else if (word == "MOD_HEIGHTS")
					lane.heights[step] = std::clamp((f32)line.Number(lane.heights[step]), 0.0f, 1.0f);
				else
					lane.curves[step] = (u8)std::min(line.Whole(lane.curves[step]), (u32)modulator::StepCurveCount - 1);
			}
		}

		static const Device* FindDevice(const std::vector<Ref<Device>>& devices, const std::vector<u32>& path, usize at) {
			if (at >= path.size() || path[at] >= devices.size())
				return nullptr;
			const Device* device = devices[path[at]].get();
			return at + 1 == path.size() ? device : FindInRack(*device, path, at + 1);
		}

		static const Device* FindInRack(const Device& device, const std::vector<u32>& path, usize at) {
			const Rack* rack = device.GetRack();
			if (!rack || at >= path.size() || path[at] >= rack->chains.size())
				return nullptr;
			return FindDevice(rack->chains[path[at]]->devices, path, at + 1);
		}

		void FindTargets() {
			for (PendingTarget& target : mTargets) {
				const auto found = mTracksByID.find(target.track);
				if (found == mTracksByID.end())
					continue;
				if (target.address.path.empty())
					target.owner = found->second->id;
				else if (const Device* device = FindDevice(found->second->devices, target.address.path, 0))
					target.owner = device->id;
			}
		}

		void Link(Draft& draft) {
			for (const PendingMapping& mapping : mMappings) {
				Device* rack = draft.EditDevice(mapping.rack);
				const Device* target = rack ? FindInRack(*rack, mapping.address.path, 0) : nullptr;
				if (target)
					rack->GetRack()->mappings.push_back({mapping.macro, {target->id, kUnresolvedParam, mapping.address.name}, mapping.address.minimum, mapping.address.maximum});
			}
			for (const PendingTarget& target : mTargets) {
				Device* modulator = draft.EditDevice(target.modulator);
				if (modulator && target.owner)
					modulator->GetModulator()->targets.push_back({{target.owner, kUnresolvedParam, target.address.name}, target.address.minimum, target.address.maximum, target.enabled});
			}
			for (const PendingSource& source : mSources) {
				const auto found = mTracksByID.find(source.track);
				Device* device = draft.EditDevice(source.device);
				if (found != mTracksByID.end() && device && device->GetSidechain())
					device->GetSidechain()->source = found->second->id;
			}
			format::BindParamNames(draft, mOut.warnings);

			std::vector<TrackID> tracks = {draft.Get().master->id};
			find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) { tracks.push_back(track.id); });
			for (const TrackID track : tracks) {
				BindChainCurves(draft, track);
				ResolveCurves(draft, track, [](DeviceID) { return nullptr; });
			}
		}

		void BindChainCurves(Draft& draft, TrackID id) {
			const std::vector<Ref<Curve>> curves = find::TrackByID(draft.Get(), id)->unresolved;
			for (const Ref<Curve>& curve : curves) {
				Line name(curve->name);
				if (name.GetWord() != "Chain")
					continue;
				const auto chain = mChainsByID.find(name.Whole());
				const bool volume = name.Rest() == GetMixerSpec(MixerParam::Volume).id;
				if (chain == mChainsByID.end() || (!volume && name.Rest() != GetMixerSpec(MixerParam::Pan).id))
					continue;
				auto bound = std::make_shared<Curve>(*curve);
				bound->key = (ParamKey)(volume ? MixerParam::Volume : MixerParam::Pan);
				bound->name = std::string(name.Rest());
				if (std::vector<Ref<Curve>>* target = draft.EditCurves(chain->second)) {
					target->push_back(bound);
					std::erase(draft.EditTrack(id)->unresolved, curve);
				}
			}
		}

		std::string_view mText;
		usize mPosition = 0;
		format::SampleFinder mSamples;
		ProjectFile& mOut;
		f64 mBPM = 120.0;
		std::vector<LoadedTrack> mTracks;
		std::unordered_map<u32, const Track*> mTracksByID;
		std::unordered_map<u32, ChainID> mChainsByID;
		std::unordered_map<u32, Ref<Sequence>> mSequences;
		std::vector<Ref<Sequence>> mUnlinked;
		u32 mModulators = 0;
		std::vector<PendingMapping> mMappings;
		std::vector<PendingTarget> mTargets;
		std::vector<PendingSource> mSources;
	};

	Status ReadLegacyProject(std::string_view text, const std::filesystem::path& folder, ProjectFile& out) {
		out = {};
		return LegacyReader(text, folder, out).Run();
	}
}
