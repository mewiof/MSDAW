#include "Build.h"
#include "Base/File.h"
#include "Base/Text.h"
#include "Devices/DeviceParams.h"
#include "Edit/CurveEdits.h"
#include "Edit/NoteEdits.h"
#include "Format/FormatShared.h"
#include "Format/LegacyNames.h"
#include "Format/ProjectFile.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <map>
#include <regex>

namespace daw::test {
	using namespace edits;

	static std::string Normalize(const std::string& text) {
		static const std::regex pattern("\"(id|owner|source|sequence)\": ([0-9]+)");
		std::map<std::string, usize> seen = {{"0", 0}};
		std::string result;
		auto last = text.cbegin();
		for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) {
			result.append(last, (*it)[2].first);
			result += "#" + std::to_string(seen.try_emplace((*it)[2].str(), seen.size()).first->second);
			last = (*it)[2].second;
		}
		return result.append(last, text.cend());
	}

	struct RichSong : Song {
		ProjectView view;
		TrackID bass = AddTrack("Bass \"deep\"");
		TrackID lead = AddTrack("Lead");
		TrackID drums = AddTrack("Drüms");
		TrackID group;
		DeviceID rack;
		DeviceID plugin;

		RichSong() {
			group = Apply([&](Draft& draft) { return GroupTracks(draft, {bass, lead}); });
			const ClipID clip = AddMIDI(bass, 0.0, 4.0, {MakeNote(0.1, 0.3, 36, 1), MakeNote(1.0 / 3.0, 2.0, 127, 127)});
			Apply([&](Draft& draft) { DuplicateClips(draft, {clip}); });
			view.clipGrids[clip] = {1, 32, false};
			const ClipID audio = AddAudio(drums, 1.5, 0.25, 2.0, 7.123456789);
			Apply([&](Draft& draft) {
				EditAudioClips(draft, {audio}, [](AudioClip& edited, const Clip&) {
					edited.warp = {true, WarpMode::Texture, 93.21, 0.1f, 33.3f, 0.7f, 0.2f};
					edited.semitones = -3.0;
					edited.cents = 12.5;
					edited.gainDb = -1.5f;
					edited.fadeIn = 0.1;
					edited.fadeOut = 0.2;
				});
				ReverseClips(draft, {audio});
				SetClipsEnabled(draft, {audio}, false);
			});

			rack = AddDevice(bass, "Rack");
			const ChainID chain = GetDevice(rack).GetRack()->chains[0]->id;
			const DeviceID inner = AddDevice(chain, "Rack");
			const DeviceID limiter = AddDevice(GetDevice(inner).GetRack()->chains[0]->id, "Limiter");
			PluginRef ref;
			ref.path = "C:/Plugins/Synth.vst3";
			ref.classID = "00112233445566778899AABBCCDDEEFF";
			ref.name = "Synth";
			ref.instrument = true;
			const Ref<Device> synth = MakePluginDevice(ref);
			plugin = synth->id;
			const DeviceID modulator = AddDevice(lead, "Modulator");
			const DeviceID duck = AddDevice(lead, "AutoSidechain");
			AddDevice(drums, "EQEight");
			Apply([&](Draft& draft) {
				InsertDevice(draft, chain, 0, synth);
				Plugin& edited = *draft.EditDevice(plugin)->GetPlugin();
				edited.state->latest = std::make_shared<PluginState>(PluginState{{0, 1, 2, 250, 255}, {9}, false});
				edited.panel = {4000000000u, 7};
				edited.scaling = EditorScaling::Scaled;
				edited.makesNotes = true;
				SetSidechainSource(draft, plugin, drums);
				SetParam(draft, {plugin, 4000000000u, "Cutoff"}, 0.123456789012345);
				AddPoint(draft, {plugin, 4000000000u, "Cutoff"}, 2.0, 0.5, -0.3f);
				AddPoint(draft, {plugin, 4000000000u, "Cutoff"}, 3.0, 0.6);
				AddPoint(draft, {chain, 0, "Volume"}, 1.0, -7.0);
				AddPoint(draft, {bass, 1, "Pan"}, 1.0, -0.25);
				AddPoint(draft, {draft.Get().master->id, (ParamKey)MixerParam::BPM, "BPM"}, 8.0, 180.0, 0.9f);

				MapMacro(draft, rack, 3, {limiter, limiter::Release, "Release"}, 900.0, 1.0, 0.0);
				MapMacro(draft, rack, 3, {plugin, 4000000000u, "Cutoff"}, 0.0, 1.0, 0.0);
				Rack& edited2 = *draft.EditDevice(rack)->GetRack();
				edited2.macros[3] = {"Dirt", Color::RGB(1, 2, 3)};
				edited2.color = Color::RGB(200, 100, 0);
				edited2.macroCount = 12;
				SetDeviceName(draft, rack, "Wobble");
				AddChain(draft, rack, "Clean");
				draft.EditChain(chain)->mixer = {-3.0, 0.5, true, false};

				AddTarget(draft, modulator, {limiter, limiter::Gain, "Gain"}, 0.0, 6.5);
				AddTarget(draft, modulator, {drums, (ParamKey)MixerParam::Volume, "Volume"}, -60.0, 0.0);
				draft.EditDevice(modulator)->GetModulator()->targets[1].enabled = false;
				draft.EditDevice(modulator)->GetModulator()->lanes[1].levels[5] = 0.333f;
				SetSidechainSource(draft, duck, drums);
				SetDevicesEnabled(draft, {duck}, false);

				SetMute(draft, {bass}, true);
				SetSolo(draft, {lead}, true, false);
				draft.EditTrack(bass)->mixer.volumeDb = -12.345678901234;
				draft.EditProject().bpm = 172.5;
				draft.EditProject().signature = {7, 8};
			});
			view.pixelsPerBeat = 77.7;
			view.scrollBeat = 12.25;
			view.grid = {3, 16, false};
			view.selectionStart = 4.0;
			view.selectionEnd = 8.0;
			view.loopEnabled = true;
			view.loopStart = 4.0;
			view.loopEnd = 8.0;
			view.tracks[group].folded = true;
			view.tracks[bass] = {false, 120.0f, true, {plugin, 4000000000u, "Cutoff"}};
			view.devices[duck].Set("scope", 2.0);
		}
	};

	TEST(ProjectFormat, RoundTripsProject) {
		const RichSong song;
		const std::string written = WriteProject(*song.project, song.view, "C:/Songs");
		ProjectFile file;
		const Status status = ReadProject(written, "C:/Songs", file);
		ASSERT_TRUE(status) << status.message;
		EXPECT_TRUE(file.warnings.empty()) << file.warnings.front();
		EXPECT_FALSE(file.legacy);
		EXPECT_EQ(Normalize(WriteProject(*file.project, file.view, "C:/Songs")), Normalize(written));

		EXPECT_EQ(Describe(file.project->tracks), "Group(Bass \"deep\" Lead) Drüms");
		const Track& bass = *file.project->tracks[0]->children[0];
		EXPECT_EQ(bass.mixer.volumeDb, -12.345678901234);
		EXPECT_EQ(bass.clips[0]->GetMIDI()->sequence, bass.clips[1]->GetMIDI()->sequence);
		const Rack& rack = *bass.devices[0]->GetRack();
		EXPECT_EQ(rack.mappings.size(), 2u);
		EXPECT_EQ(rack.mappings[0].target.owner.value, rack.chains[0]->devices[1]->GetRack()->chains[0]->devices[0]->id.value);
		EXPECT_EQ(rack.mappings[0].target.key, (ParamKey)limiter::Release);
		const Plugin& plugin = *rack.chains[0]->devices[0]->GetPlugin();
		EXPECT_EQ(plugin.state->latest->data, (std::vector<u8>{0, 1, 2, 250, 255}));
		EXPECT_EQ(plugin.values[0].value, 0.123456789012345);
		EXPECT_EQ(file.project->tracks[0]->children[1]->devices[0]->GetModulator()->seed, song.project->tracks[0]->children[1]->devices[0]->GetModulator()->seed);
		const Device& duck = *file.project->tracks[0]->children[1]->devices[1];
		EXPECT_EQ(duck.GetSidechain()->source, file.project->tracks[1]->id);
		EXPECT_FALSE(duck.enabled);
		EXPECT_EQ(file.view.tracks.at(bass.id).shown.owner.value, rack.chains[0]->devices[0]->id.value);
	}

	TEST(ProjectFormat, SavesReferencesWithoutLabel) {
		Song song;
		const TrackID track = song.AddTrack("Pad");
		const DeviceID rack = song.AddDevice(track, "Rack");
		const ChainID chain = song.GetDevice(rack).GetRack()->chains[0]->id;
		const DeviceID limiter = song.AddDevice(chain, "Limiter");
		const DeviceID modulator = song.AddDevice(track, "Modulator");
		song.Apply([&](Draft& draft) {
			AddPoint(draft, {track, (ParamKey)MixerParam::Pan, {}}, 1.0, 0.5);
			AddPoint(draft, {chain, (ParamKey)MixerParam::Volume, {}}, 1.0, -7.0);
			AddPoint(draft, {limiter, limiter::Release, {}}, 1.0, 80.0);
			AddPoint(draft, {draft.Get().master->id, (ParamKey)MixerParam::BPM, {}}, 1.0, 80.0);
			MapMacro(draft, rack, 0, {limiter, limiter::Gain, {}}, 0.0, 12.0, 0.0);
			AddTarget(draft, modulator, {chain, (ParamKey)MixerParam::Pan, {}}, -1.0, 1.0);
		});
		ProjectView view;
		view.tracks[track] = {false, 0.0f, true, {limiter, limiter::Release, {}}};
		ProjectFile file;
		ASSERT_TRUE(ReadProject(WriteProject(*song.project, view, {}), {}, file));
		EXPECT_TRUE(file.warnings.empty()) << file.warnings.front();
		const Track& pad = *file.project->tracks[0];
		const Rack& loaded = *pad.devices[0]->GetRack();
		const Device& inner = *loaded.chains[0]->devices[0];
		EXPECT_EQ(pad.curves.at(0)->key, (ParamKey)MixerParam::Pan);
		EXPECT_EQ(loaded.chains[0]->curves.at(0)->key, (ParamKey)MixerParam::Volume);
		EXPECT_EQ(inner.curves.at(0)->key, (ParamKey)limiter::Release);
		EXPECT_EQ(file.project->master->curves.at(0)->key, (ParamKey)MixerParam::BPM);
		EXPECT_EQ(loaded.mappings.at(0).target.key, (ParamKey)limiter::Gain);
		EXPECT_EQ(pad.devices[1]->GetModulator()->targets.at(0).param.key, (ParamKey)MixerParam::Pan);
		EXPECT_EQ(file.view.tracks.at(pad.id).shown.owner.value, inner.id.value);
	}

	TEST(ProjectFormat, LoadsGetNewIDs) {
		const RichSong song;
		const std::string written = WriteProject(*song.project, song.view, {});
		ProjectFile first;
		ProjectFile second;
		ASSERT_TRUE(ReadProject(written, {}, first));
		ASSERT_TRUE(ReadProject(written, {}, second));
		EXPECT_NE(first.project->tracks[0]->id, second.project->tracks[0]->id);
		EXPECT_EQ(find::TrackByID(*second.project, first.project->tracks[0]->id), nullptr);
	}

	TEST(ProjectFormat, UnusedNotesAreNotSaved) {
		Song song;
		const TrackID track = song.AddTrack();
		const ClipID clip = song.AddMIDI(track, 0.0, 4.0, {MakeNote(0.0)});
		song.Apply([&](Draft& draft) { DeleteClips(draft, {clip}); });
		ProjectFile file;
		ASSERT_TRUE(ReadProject(WriteProject(*song.project, {}, {}), {}, file));
		EXPECT_TRUE(file.project->sequences.empty());
	}

	TEST(ProjectFormat, DamagedFilesReportReason) {
		const RichSong song;
		const std::string written = WriteProject(*song.project, song.view, {});
		ProjectFile file;
		EXPECT_FALSE(ReadProject("", {}, file));
		EXPECT_FALSE(ReadProject("{}", {}, file));
		EXPECT_FALSE(ReadProject(written.substr(0, written.size() / 2), {}, file));
		EXPECT_FALSE(ReadProject("{\"format\": \"MSDAW project\", \"version\": 999}", {}, file));
		EXPECT_FALSE(ReadLegacyProject("hello", {}, file));
		ASSERT_TRUE(ReadProject("{\"format\": \"MSDAW project\", \"version\": 1}", {}, file));
		EXPECT_EQ(file.project->bpm, 120.0);
		EXPECT_TRUE(file.project->master->IsMaster());
	}

	TEST(ProjectFormat, ClampsValuesToRange) {
		const std::string text = R"({"format": "MSDAW project", "version": 1, "bpm": 1e30, "tracks": [
			{"id": 1, "name": "T", "volume": 500, "pan": -9, "devices": [
				{"id": 2, "type": "Limiter", "values": {"Gain": 1e9, "Nonsense": 1}},
				{"id": 3, "type": "Reverb"},
				{"id": 4, "type": "Rack", "rack": {"mappings": [{"macro": 0, "owner": 2, "param": "Gain"}, {"macro": 0, "owner": 77, "param": "Gain"}], "chains": []}}],
			"clips": [{"name": "Lost", "start": -5, "length": 0, "sequence": 9}],
			"automation": [{"param": "Wobble", "points": [[0, 0]]}]}]})";
		ProjectFile file;
		ASSERT_TRUE(ReadProject(text, {}, file));
		const Track& track = *file.project->tracks[0];
		EXPECT_EQ(file.project->bpm, kMaxBPM);
		EXPECT_EQ(track.mixer.pan, -1.0);
		EXPECT_EQ(track.devices.size(), 2u);
		EXPECT_EQ(track.devices[0]->values[limiter::Gain], 24.0);
		EXPECT_TRUE(track.devices[1]->GetRack()->mappings.empty());
		EXPECT_EQ(track.clips[0]->start, 0.0);
		EXPECT_NE(find::SequenceByID(*file.project, track.clips[0]->GetMIDI()->sequence), nullptr);
		EXPECT_TRUE(track.curves.empty());
		EXPECT_GE(file.warnings.size(), 3u);
	}

	TEST(ProjectFormat, LimitsSoundsAndCurves) {
		const std::string text = R"({"format": "MSDAW project", "version": 1, "tracks": [
			{"id": 1, "clips": [
				{"file": "C:/a.wav", "start": 1e18, "length": 1e300, "gain": 1000, "semitones": -1e6, "warp": {"bpm": 0, "grainMs": 0}},
				{"start": 0, "sequence": 5, "length": 1e30, "offset": 1e30}],
			"devices": [{"id": 2, "type": "Limiter", "automation": [{"param": "Gain", "points": [[1e16, 1e30], [0, -1e30]]}]}],
			"automation": [{"param": "Volume", "points": [[0, 1e30]]}]}],
			"sequences": [{"id": 5, "notes": [[1e30, 1e30, 60, 100]]}], "view": {"loop": [0, 1e30], "scrollBeat": 1e30}})";
		ProjectFile file;
		ASSERT_TRUE(ReadProject(text, {}, file));
		constexpr f64 kFar = 1e8;
		const Track& track = *file.project->tracks[0];
		const Clip& sound = *track.clips[1];
		EXPECT_LT(sound.start, kFar);
		EXPECT_LT(clips::GetLength(sound, TempoMap()), kFar);
		EXPECT_EQ(sound.GetAudio()->gainDb, 24.0f);
		EXPECT_EQ(sound.GetAudio()->semitones, -48.0);
		EXPECT_EQ(sound.GetAudio()->warp.bpm, 20.0);
		EXPECT_EQ(sound.GetAudio()->warp.grainMs, 20.0f);
		EXPECT_LT(track.clips[0]->GetMIDI()->length + track.clips[0]->GetMIDI()->offset, kFar);
		EXPECT_LT(file.project->sequences[0]->notes[0].GetEnd(), kFar);
		EXPECT_EQ(track.curves[0]->points[0].value, kMaxVolumeDb);
		EXPECT_EQ(track.devices[0]->curves[0]->points[0].value, FindParam(*FindDeviceType("Limiter"), "Gain")->minimum);
		EXPECT_LT(track.devices[0]->curves[0]->points[1].beat, kFar);
		EXPECT_LT(file.view.loopEnd, kFar);
		EXPECT_LT(file.view.scrollBeat, kFar);
	}

	TEST(ProjectFormat, KeepsFinestGrid) {
		Song song;
		const ClipID clip = song.AddMIDI(song.AddTrack(), 0.0, 4.0);
		ProjectView view;
		view.grid = {3, 128, false};
		view.clipGrids[clip] = {1, 128, false};
		ProjectFile file;
		ASSERT_TRUE(ReadProject(WriteProject(*song.project, view, {}), {}, file));
		EXPECT_EQ(file.view.grid, view.grid);
		EXPECT_EQ(file.view.clipGrids.at(file.project->tracks[0]->clips[0]->id), view.clipGrids[clip]);
	}

	TEST(ProjectFormat, RacksHaveAChain) {
		const std::string text = R"({"format": "MSDAW project", "version": 1, "tracks": [{"id": 1, "devices": [
			{"id": 2, "type": "Rack"},
			{"id": 3, "type": "Rack", "rack": {"chains": [{"id": 4, "devices": [{"id": 5, "type": "Rack", "rack": {"chains": []}}]}]}}]}]})";
		ProjectFile file;
		ASSERT_TRUE(ReadProject(text, {}, file));
		const std::vector<Ref<Device>>& devices = file.project->tracks[0]->devices;
		EXPECT_EQ(devices[0]->GetRack()->chains.size(), 1u);
		ASSERT_EQ(devices[1]->GetRack()->chains.size(), 1u);
		EXPECT_EQ(devices[1]->GetRack()->chains[0]->devices.at(0)->GetRack()->chains.size(), 1u);
	}

	TEST(ProjectFormat, LooksForSampleOnce) {
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / "msdaw-finder-test";
		std::filesystem::create_directories(folder);
		ASSERT_TRUE(WriteFileAtomic(folder / "Kick.wav", "x"));
		format::SampleFinder finder(folder);
		EXPECT_EQ(TextPath(finder.Find("", "C:/Gone/Kick.wav")), folder / "Kick.wav");
		EXPECT_EQ(finder.Find("", "C:/Gone/Snare.wav"), PathText("C:/Gone/Snare.wav"));
		std::filesystem::rename(folder / "Kick.wav", folder / "Snare.wav");
		EXPECT_EQ(TextPath(finder.Find("", "C:/Gone/Kick.wav")), folder / "Kick.wav");
		EXPECT_EQ(finder.Find("", "C:/Gone/Snare.wav"), PathText("C:/Gone/Snare.wav"));
		EXPECT_EQ(TextPath(finder.Find("Snare.wav", "C:/Gone/Snare.wav")), folder / "Snare.wav");
		std::filesystem::remove_all(folder);
	}

	TEST(ProjectFormat, FindsSamplesAfterFolderMove) {
		const std::filesystem::path root = std::filesystem::temp_directory_path() / "msdaw-format-test";
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root / "Old/Samples");
		std::filesystem::create_directories(root / "Neu ü/Samples");
		ASSERT_TRUE(WriteFileAtomic(root / "Old/Samples/kick.wav", "x"));

		Song song;
		AudioClip audio;
		audio.path = PathText(root / "Old/Samples/kick.wav");
		audio.length = 1.0;
		const TrackID track = song.AddTrack();
		song.Apply([&](Draft& draft) { return AddAudioClip(draft, track, 0.0, audio, "Kick"); });
		ASSERT_TRUE(SaveProject(root / "Old/song.msdaw", *song.project, {}));
		std::filesystem::rename(root / "Old/Samples/kick.wav", root / "Neu ü/Samples/kick.wav");
		std::filesystem::rename(root / "Old/song.msdaw", root / "Neu ü/song.msdaw");

		ProjectFile file;
		ASSERT_TRUE(LoadProject(root / "Neu ü/song.msdaw", file));
		EXPECT_EQ(TextPath(file.project->tracks[0]->clips[0]->GetAudio()->path), root / "Neu ü/Samples/kick.wav");
		std::filesystem::remove_all(root);
	}
	TEST(ProjectFormat, RelativePathsArePortable) {
		Song song;
		const TrackID track = song.AddTrack("Drums");
		AudioClip audio;
		audio.path = "C:/Songs/Samples/Kick.wav";
		song.Apply([&](Draft& draft) { edits::AddAudioClip(draft, track, 0.0, audio, "Kick"); });
		const std::string written = WriteProject(*song.project, {}, "C:/Songs");
		EXPECT_NE(written.find("\"relative\": \"Samples/Kick.wav\""), std::string::npos) << written;

		const std::filesystem::path folder = std::filesystem::temp_directory_path() / "msdaw-relative-test";
		std::filesystem::create_directories(folder / "Samples");
		ASSERT_TRUE(WriteFileAtomic(folder / "Samples" / "Kick.wav", "x"));
		for (const char* separator : {"/", "\\\\"}) {
			std::string text = written;
			text.replace(text.find("Samples/Kick.wav\"", text.find("relative")) + 7, 1, separator);
			ProjectFile file;
			ASSERT_TRUE(ReadProject(text, folder, file));
			EXPECT_EQ(TextPath(file.project->tracks[0]->clips[0]->GetAudio()->path), folder / "Samples" / "Kick.wav");
		}
		std::filesystem::remove_all(folder);
	}

	static constexpr const char* kLegacy = R"(PROJECT_BEGIN
VERSION 8
BPM 140
PLAYHEAD_BEAT 0
LOOP_EN 1
LOOP_START_BEAT 8
LOOP_END_BEAT 16
VIEW_PPB 50
VIEW_SEL_START 8
VIEW_SEL_END 16
VIEW_SCROLL_X 100
VIEW_SCROLL_Y 20
VIEW_GRID_NUM 1
VIEW_GRID_DEN 16
VIEW_GRID_AUTO 0
TRACK_BEGIN
ID 11
NAME "Drums"
COLOR 4278190335
VOL -3
PAN 0
MUTE 0
SOLO 0
GROUP 1
COLLAPSED 1
TRACK_END
TRACK_BEGIN
ID 12
NAME "The "Kick""
COLOR 0
VOL 0
PAN -0.5
MUTE 1
SOLO 0
GROUP 0
COLLAPSED 0
CLIP_GRID_NEXT 1 32
CLIP_BEGIN MIDI
CLIP_NAME "One"
START 4
DUR 4
OFFSET 0.5
ENABLED 0
SEQ 3
NOTE 36 100 0.5 0.25
NOTE 38 0 0 0
CLIP_END
CLIP_GRID_NEXT 1 4
CLIP_BEGIN MIDI
CLIP_NAME "Two"
START 0
DUR 2
OFFSET 0
ENABLED 1
SEQ 3
NOTE 36 100 0.5 0.25
CLIP_END
CLIP_BEGIN AUDIO
CLIP_NAME "Loop"
START 10
DUR 7
OFFSET 1.4
ENABLED 1
PATH "C:\nowhere\loop.wav"
WARP 0
WARP_MODE 2
SEG_BPM 100
TRANSPOSE 12
TRANSPOSE_FINE 0
GRAIN_MS 50
FLUX 0.25
TRANSIENT_ENV 0.75
FORMANTS 0.5
REVERSED 1
CLIP_END
CLIP_BEGIN AUDIO
START 20
DUR 5
OFFSET 0
PATH "C:\nowhere\loop.wav"
WARP 1
WARP_MODE 0
SEG_BPM 100
TRANSPOSE 12
CLIP_END
TRACK_END
PARENT_IDX 0
TRACK_BEGIN
ID 13
NAME "Bass"
VOL 0
PAN 0
MUTE 0
SOLO 1
GROUP 0
COLLAPSED 0
PROCESSOR Rack
PROC_SCALING 0
RACK_NAME "Growl"
RACK_COLOR 0
RACK_MACRO_COUNT 10
RACK_VIEW 1 0 1 0
MACRO 1 "Bite" 4278190335
MMAP 1 "0.0" "Cutoff" 0.2 0.8
MMAP 1 "0.1" "Gain" 0 12
CHAIN_BEGIN
CHAIN_ID 71
CHAIN_NAME "Main"
CHAIN_COLOR 0
CHAIN_MUTE 0
CHAIN_SOLO 0
CHAIN_VOL -6
CHAIN_PAN 0
PROCESSOR VST3
PROC_SCALING 2
PROC_PANEL 2 0
VST3_BEGIN
PATH "C:\Plugins\Synth.vst3"
CLASSID "00112233445566778899AABBCCDDEEFF"
CHUNK AAEC
CTRL_CHUNK AwQ=
PARAMS_BEGIN
P 0 0.5
PARAMS_END
VST3_END
PROCESSOR_END
PROCESSOR Limiter
PROC_SCALING 0
PARAMS_BEGIN
P "Gain" 3.5
P "Ceiling" -1
PARAMS_END
PROCESSOR_END
CHAIN_END
PARAMS_BEGIN
P "Macro 2" 64
PARAMS_END
PROCESSOR_END
PROCESSOR AutoSidechain
PROC_SCALING 0
SC_SOURCE 12
SC_SOURCE_NAME "The Kick"
PARAMS_BEGIN
P "Thresh" -30
PARAMS_END
PROCESSOR_END
PROCESSOR EQEight
EQ_VIEW 3 1 0 15
EQ_OVERSAMPLE 1
PARAMS_BEGIN
P "Gain 4A" 5.5
PARAMS_END
PROCESSOR_END
PROCESSOR Modulator
MOD_LEVELS 0 1 0.5 0 0 0 0 0 0 0 0 0 0 0 0 0 0
MOD_CURVES 1 4 4 4 4 4 4 4 4 4 4 4 4 4 4 4 4
MOD_TARGET 13 "0.0.1" "Release" 10 200 1
MOD_TARGET 12 "" "Volume" -60 0 0
PARAMS_BEGIN
P "Mode" 2
PARAMS_END
PROCESSOR_END
PROCESSOR VST
VST_BEGIN
PATH "C:\Plugins\Old.dll"
PARAMS_BEGIN
P 0 0.25
P 1 1
PARAMS_END
VST_END
PROCESSOR_END
AUTO_BEGIN "Volume"
PT 0 -60 0.5
PT 4 0 0
AUTO_END
AUTO_BEGIN "Macro 2"
PT 0 0 0
AUTO_END
AUTO_BEGIN "Chain 71 Pan"
PT 1 1 0
AUTO_END
AUTO_BEGIN "Cutoff"
PT 1 1 0
AUTO_END
AUTO_BEGIN "Thresh"
PT 1 -20 0
AUTO_END
TRACK_END
MASTER_BEGIN
TRACK_BEGIN
ID 14
NAME "Master"
VOL -1
AUTO_BEGIN "BPM"
PT 0 140 0
PT 16 70 0
AUTO_END
TRACK_END
MASTER_END
PROJECT_END
)";

	TEST(LegacyFormat, ReadsTracksClipsAndView) {
		ProjectFile file;
		ASSERT_TRUE(ReadLegacyProject(kLegacy, {}, file));
		const Project& project = *file.project;
		EXPECT_TRUE(file.legacy);
		EXPECT_EQ(project.bpm, 140.0);
		EXPECT_EQ(Describe(project.tracks), "Drums(The \"Kick\") Bass");
		EXPECT_EQ(project.tracks[0]->color, Color::RGB(255, 0, 0));
		EXPECT_TRUE(file.view.tracks.at(project.tracks[0]->id).folded);
		EXPECT_EQ(file.view.scrollBeat, 2.0);
		EXPECT_EQ(file.view.grid, (GridSetting{1, 16, false}));

		const Track& kick = *project.tracks[0]->children[0];
		EXPECT_TRUE(kick.mixer.mute);
		ASSERT_EQ(kick.clips.size(), 4u);
		EXPECT_EQ(kick.clips[0]->name, "Two");
		EXPECT_FALSE(kick.clips[1]->enabled);
		EXPECT_EQ(kick.clips[0]->GetMIDI()->sequence, kick.clips[1]->GetMIDI()->sequence);
		EXPECT_EQ(file.view.clipGrids.at(kick.clips[1]->id), (GridSetting{1, 32, false}));
		EXPECT_FALSE(file.view.clipGrids.contains(kick.clips[0]->id));
		const Sequence& sequence = *find::SequenceByID(project, kick.clips[0]->GetMIDI()->sequence);
		ASSERT_EQ(sequence.notes.size(), 2u);
		EXPECT_EQ(sequence.notes[0].velocity, 1);
		EXPECT_EQ(sequence.notes[0].duration, kMinNoteLength);
	}

	TEST(LegacyFormat, AudioWindowsKeepBeats) {
		ProjectFile file;
		ASSERT_TRUE(ReadLegacyProject(kLegacy, {}, file));
		const TempoMap tempo(140.0);
		const Track& kick = *file.project->tracks[0]->children[0];
		const Clip& tape = *kick.clips[2];
		EXPECT_NEAR(clips::GetLength(tape, tempo), 7.0, 1e-9);
		EXPECT_NEAR(tape.GetAudio()->length, 6.0, 1e-9);
		EXPECT_NEAR(tape.GetAudio()->offset, 1.2, 1e-9);
		EXPECT_TRUE(tape.GetAudio()->reversed);
		const Clip& warped = *kick.clips[3];
		EXPECT_NEAR(clips::GetLength(warped, tempo), 5.0, 1e-9);
		EXPECT_NEAR(warped.GetAudio()->length, 3.0, 1e-9);
	}

	TEST(LegacyFormat, ReadsDevicesAndLinks) {
		ProjectFile file;
		ASSERT_TRUE(ReadLegacyProject(kLegacy, {}, file));
		EXPECT_TRUE(file.warnings.empty()) << file.warnings.front();
		const Track& bass = *file.project->tracks[1];
		const Track& kick = *file.project->tracks[0]->children[0];
		ASSERT_EQ(bass.devices.size(), 5u);
		const Device& rack = *bass.devices[0];
		EXPECT_EQ(rack.name, "Growl");
		EXPECT_EQ(rack.values[1], 64.0);
		EXPECT_EQ(rack.GetRack()->macroCount, 10u);
		EXPECT_EQ(rack.GetRack()->macros[1].title, "Bite");
		const Chain& chain = *rack.GetRack()->chains[0];
		EXPECT_EQ(chain.mixer.volumeDb, -6.0);
		const Device& limiter = *chain.devices[1];
		EXPECT_EQ(limiter.values[limiter::Gain], 3.5);

		const Plugin& synth = *chain.devices[0]->GetPlugin();
		EXPECT_EQ(synth.ref.name, "Synth");
		EXPECT_EQ(synth.scaling, EditorScaling::Scaled);
		EXPECT_EQ(synth.state->latest->data, (std::vector<u8>{0, 1, 2}));
		EXPECT_EQ(synth.state->latest->controller, (std::vector<u8>{3, 4}));
		EXPECT_EQ(synth.legacyPanel, (std::vector<u32>{2, 0}));
		EXPECT_TRUE(synth.legacyValues.empty());
		const Plugin& old = *bass.devices[4]->GetPlugin();
		EXPECT_EQ(old.ref.format, PluginFormat::VST2);
		EXPECT_EQ(old.values.size(), 2u);

		ASSERT_EQ(rack.GetRack()->mappings.size(), 2u);
		EXPECT_EQ(rack.GetRack()->mappings[0].target.key, kUnresolvedParam);
		EXPECT_EQ(rack.GetRack()->mappings[1].target, (ParamRef{limiter.id, limiter::Gain, ""}));
		EXPECT_EQ(bass.devices[1]->GetSidechain()->source, kick.id);
		EXPECT_EQ(bass.devices[2]->values[eqeight::Oversample], 1.0);
		EXPECT_EQ(file.view.devices.at(bass.devices[2]->id).Get("range", 0.0), 15.0);
		const Modulator& modulator = *bass.devices[3]->GetModulator();
		EXPECT_EQ(modulator.lanes[0].levels[1], 0.5f);
		EXPECT_EQ(modulator.lanes[1].curves[0], 4);
		ASSERT_EQ(modulator.targets.size(), 2u);
		EXPECT_EQ(modulator.targets[0].param, (ParamRef{limiter.id, limiter::Release, ""}));
		EXPECT_EQ(modulator.targets[1].param, (ParamRef{kick.id, (ParamKey)MixerParam::Volume, ""}));
		EXPECT_FALSE(modulator.targets[1].enabled);
	}

	TEST(LegacyFormat, UnresolvedCurvesWaitForPlugin) {
		ProjectFile file;
		ASSERT_TRUE(ReadLegacyProject(kLegacy, {}, file));
		const Track& bass = *file.project->tracks[1];
		const DeviceID rack = bass.devices[0]->id;
		const DeviceID synth = bass.devices[0]->GetRack()->chains[0]->devices[0]->id;
		EXPECT_EQ(bass.curves.size(), 1u);
		EXPECT_EQ(bass.devices[0]->curves.size(), 1u);
		EXPECT_EQ(bass.devices[0]->GetRack()->chains[0]->curves[0]->key, (ParamKey)MixerParam::Pan);
		EXPECT_EQ(file.project->master->curves[0]->key, (ParamKey)MixerParam::BPM);
		ASSERT_EQ(bass.unresolved.size(), 2u);

		ProjectFile again;
		ASSERT_TRUE(ReadProject(WriteProject(*file.project, file.view, {}), {}, again));
		EXPECT_EQ(again.project->tracks[1]->unresolved.size(), 2u);
		EXPECT_EQ(again.project->tracks[1]->devices[0]->GetRack()->mappings[0].target.name, "Cutoff");

		const std::vector<PluginParamName> params = {{900, "Attack"}, {500, "Cutoff"}, {7, "Mix"}};
		Draft draft(file.project);
		EXPECT_TRUE(BindPluginParams(draft, synth, params));
		ResolveCurves(draft, bass.id, [&](DeviceID device) { return device == synth ? &params : nullptr; });
		const Ref<Project> bound = draft.Finish();
		EXPECT_EQ(find::DeviceByID(*bound, rack).device->GetRack()->mappings[0].target.key, 500u);
		EXPECT_EQ(find::DeviceByID(*bound, synth).device->GetPlugin()->panel, (std::vector<ParamKey>{7, 900}));
		EXPECT_EQ(find::DeviceByID(*bound, synth).device->curves[0]->key, 500u);
		EXPECT_EQ(find::DeviceByID(*bound, bass.devices[1]->id).device->curves[0]->key, (ParamKey)autosidechain::Threshold);
		EXPECT_TRUE(find::TrackByID(*bound, bass.id)->unresolved.empty());
	}

	TEST(LegacyFormat, ReadsBothLineEndings) {
		const std::string unix = kLegacy;
		const std::string windows = std::regex_replace(unix, std::regex("\n"), "\r\n");
		ProjectFile a;
		ProjectFile b;
		ASSERT_TRUE(ReadLegacyProject(unix, {}, a));
		ASSERT_TRUE(ReadLegacyProject(windows, {}, b));
		EXPECT_EQ(Normalize(WriteProject(*a.project, a.view, {})), Normalize(WriteProject(*b.project, b.view, {})));
	}

	TEST(LegacyFormat, CurvesFollowMovedDevices) {
		const std::string text = R"(PROJECT_BEGIN
TRACK_BEGIN
ID 1
NAME "Bus"
GROUP 1
PROCESSOR Rack
CHAIN_BEGIN
PROCESSOR VST
VST_BEGIN
PATH "C:\Synth.dll"
VST_END
PROCESSOR_END
CHAIN_END
PROCESSOR_END
PROCESSOR Limiter
PROCESSOR_END
CLIP_BEGIN MIDI
START 0
DUR 4
NOTE 60 100 0 1
CLIP_END
AUTO_BEGIN "Volume"
PT 0 -6 0
AUTO_END
AUTO_BEGIN "Macro 1"
PT 0 1000 0
AUTO_END
AUTO_BEGIN "Cutoff"
PT 0 1000 0
AUTO_END
AUTO_BEGIN "Gain"
PT 0 3 0
AUTO_END
TRACK_END
PROJECT_END
)";
		ProjectFile file;
		ASSERT_TRUE(ReadLegacyProject(text, {}, file));
		const Track& group = *file.project->tracks[0];
		const Track& moved = *group.children[0];
		EXPECT_EQ(group.curves.size(), 1u);
		EXPECT_EQ(group.devices[0]->curves.size(), 1u);
		EXPECT_TRUE(group.unresolved.empty());
		ASSERT_EQ(moved.devices[0]->curves.size(), 1u);
		EXPECT_EQ(moved.devices[0]->curves[0]->points[0].value, kMacroMaximum);
		ASSERT_EQ(moved.unresolved.size(), 1u);

		const DeviceID synth = moved.devices[0]->GetRack()->chains[0]->devices[0]->id;
		const std::vector<PluginParamName> params = {{3, "Cutoff"}};
		Draft draft(file.project);
		ResolveCurves(draft, moved.id, [&](DeviceID device) { return device == synth ? &params : nullptr; });
		const Ref<Project> bound = draft.Finish();
		EXPECT_EQ(find::DeviceByID(*bound, synth).device->curves.at(0)->points[0].value, 1.0);
	}

	TEST(LegacyFormat, LinesOfOtherDevicesAreIgnored) {
		ProjectFile file;
		ASSERT_TRUE(ReadLegacyProject("PROJECT_BEGIN\nTRACK_BEGIN\nPROCESSOR AutoSidechain\nEQ_OVERSAMPLE 1\nEQ_VIEW 1 1 1 1\nPROCESSOR_END\nTRACK_END\nPROJECT_END\n", {}, file));
		const Device& device = *file.project->tracks[0]->devices[0];
		EXPECT_EQ(device.values, MakeDevice("AutoSidechain")->values);
	}

	TEST(LegacyFormat, GroupClipsMoveToTrack) {
		std::string text = kLegacy;
		const std::string mark = "COLLAPSED 1\n";
		text.insert(text.find(mark) + mark.size(), "PROCESSOR VST\nVST_BEGIN\nPATH \"C:\\Synth.dll\"\nVST_END\nPROCESSOR_END\nPROCESSOR Limiter\nPARAMS_BEGIN\nPARAMS_END\nPROCESSOR_END\nCLIP_BEGIN MIDI\nSTART 0\nDUR 4\nNOTE 60 100 0 1\nCLIP_END\n");
		text.replace(text.find("MOD_TARGET 12 \"\" \"Volume\""), 26, "MOD_TARGET 11 \"1\" \"Release\"");
		ProjectFile file;
		ASSERT_TRUE(ReadLegacyProject(text, {}, file));
		EXPECT_EQ(Describe(file.project->tracks), "Drums(Drums The \"Kick\") Bass");
		const Track& group = *file.project->tracks[0];
		EXPECT_TRUE(group.clips.empty());
		ASSERT_EQ(group.devices.size(), 1u);
		EXPECT_EQ(group.devices[0]->type, "Limiter");
		EXPECT_EQ(group.children[0]->devices.size(), 1u);
		EXPECT_EQ(file.warnings.size(), 1u);
		EXPECT_EQ(file.project->tracks[1]->devices[3]->GetModulator()->targets[1].param.owner.value, group.devices[0]->id.value);
	}
}
