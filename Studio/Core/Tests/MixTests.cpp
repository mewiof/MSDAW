#include "Stage.h"

#include <random>

namespace daw::test {
	namespace {
		struct Desk : Stage {
			using Stage::Stage;

			std::vector<f32> heard;

			void Hear(usize frames) {
				Update();
				const Stereo out = Render(frames);
				heard.insert(heard.end(), out.left.begin(), out.left.end());
			}

			TrackID AddSource(const std::string& name, f64 level) {
				const TrackID track = song.AddTrack(name);
				const std::string path = "C:/" + name + ".wav";
				SetSample(MakeSignal(960000, [&](usize) { return level; }), path);
				AddClip(track, path);
				return track;
			}

			TrackID AddClick(const std::string& name) {
				const TrackID track = song.AddTrack(name);
				SetSample(MakeSignal(96000, [&](usize i) { return i == kBeat ? 0.5 : 0.0; }), "C:/click.wav");
				AddClip(track, "C:/click.wav");
				return track;
			}

			void AddClip(TrackID track, const std::string& path) {
				AudioClip audio;
				audio.path = path;
				audio.length = (f64)samples.at(path)->GetFrames() / 48000.0;
				audio.fileLength = audio.length;
				song.Apply([&](Draft& draft) { return edits::AddAudioClip(draft, track, 0.0, audio, ""); });
			}

			struct NewRack {
				DeviceID id;
				std::vector<ChainID> chains;
			};
			NewRack AddRack(OwnerID host, usize chains) {
				NewRack rack;
				rack.id = song.AddDevice(host, "Rack");
				while (song.GetDevice(rack.id).GetRack()->chains.size() < chains)
					song.Apply([&](Draft& draft) { edits::AddChain(draft, rack.id, ""); });
				for (const Ref<Chain>& chain : song.GetDevice(rack.id).GetRack()->chains)
					rack.chains.push_back(chain->id);
				return rack;
			}

			void SetSolo(TrackID track, bool solo) {
				song.Apply([&](Draft& draft) { edits::SetSolo(draft, {track}, solo, false); });
			}
			void SetMute(TrackID track, bool mute) {
				song.Apply([&](Draft& draft) { edits::SetMute(draft, {track}, mute); });
			}
			void Listen(DeviceID device, TrackID source) {
				song.Apply([&](Draft& draft) { edits::SetSidechainSource(draft, device, source); });
			}

			f64 Measure() {
				Update();
				Play();
				return Render(1024).left.back();
			}
			i64 FindClick() {
				Update();
				Play();
				const Stereo out = Render(3 * kBeat);
				for (usize i = 0; i < out.GetFrames(); ++i) {
					if (out.left[i] != 0.0f)
						return (i64)i;
				}
				return -1;
			}
		};
	}

	TEST(Mix, VolumeAndPan) {
		Desk stage;
		const TrackID track = stage.AddSource("A", 0.5);
		stage.Update();
		stage.Play();
		Stereo out = stage.Render(256);
		EXPECT_EQ(out.left[0], 0.5f);
		stage.SetParam(track, (ParamKey)MixerParam::Volume, -6.0);
		stage.SetParam(track, (ParamKey)MixerParam::Pan, 0.25);
		stage.Update();
		out = stage.Render(512);
		EXPECT_NEAR(out.left.back(), 0.5 * dsp::DbToGain(-6.0) * 0.75, 1e-6);
		EXPECT_NEAR(out.right.back(), 0.5 * dsp::DbToGain(-6.0), 1e-6);
		for (usize i = 1; i < 512; ++i)
			ASSERT_LT(std::abs(out.left[i] - out.left[i - 1]), 0.005f);
		stage.SetParam(track, (ParamKey)MixerParam::Volume, kMinVolumeDb);
		stage.Update();
		EXPECT_EQ(stage.Render(512).left.back(), 0.0f);
	}

	TEST(Mix, MetersArePostFader) {
		Desk stage;
		const TrackID track = stage.AddSource("A", 0.5);
		stage.SetParam(track, (ParamKey)MixerParam::Pan, 1.0);
		stage.Measure();
		const std::array<f32, 2> peak = stage.compiler.FindTrack(track)->meter.Take();
		EXPECT_EQ(peak[0], 0.0f);
		EXPECT_EQ(peak[1], 0.5f);
		EXPECT_EQ(stage.compiler.FindTrack(track)->meter.Take()[1], 0.0f);
		stage.SetMute(track, true);
		stage.Measure();
		stage.compiler.FindTrack(track)->meter.Take();
		stage.Render(256);
		EXPECT_EQ(stage.compiler.FindTrack(track)->meter.Take()[1], 0.0f);
	}

	TEST(Mix, SoloAndMuteWithGroups) {
		Desk stage;
		const TrackID a = stage.AddSource("A", 0.1);
		const TrackID b = stage.AddSource("B", 0.2);
		const TrackID c = stage.AddSource("C", 0.4);
		const TrackID group = stage.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {a, b}); });
		const auto expect = [&](f64 level, const std::string& what) { EXPECT_NEAR(stage.Measure(), level, 1e-6) << what; };
		expect(0.7, "all");
		stage.SetSolo(a, true);
		expect(0.1, "1 track in a group");
		stage.SetSolo(c, true);
		expect(0.5, "+ 1 outside");
		stage.SetSolo(a, false);
		stage.SetSolo(c, false);
		stage.SetSolo(group, true);
		expect(0.3, "solo of a group");
		stage.SetSolo(a, true);
		expect(0.3, "solo of a group + inner mute");
		stage.SetSolo(group, false);
		stage.SetSolo(a, false);
		stage.SetMute(group, true);
		expect(0.4, "a muted group");
		stage.SetSolo(a, true);
		expect(0.0, "solo in a muted group");
		stage.SetMute(group, false);
		stage.SetMute(a, true);
		expect(0.1, "solo + mute on 1 track");
		stage.SetSolo(a, false);
		expect(0.6, "mute alone");
	}

	TEST(Mix, MuteFadesThenSleeps) {
		Desk stage;
		const TrackID track = stage.AddSource("A", 0.5);
		const DeviceID gain = stage.AddPlugin(track, "Gain");
		stage.Update();
		stage.Play();
		stage.Render(1024);
		stage.SetMute(track, true);
		stage.Update();
		Stereo out = stage.Render(1024);
		for (usize i = 1; i < out.GetFrames(); ++i)
			ASSERT_LT(std::abs(out.left[i] - out.left[i - 1]), 0.003f) << i;
		EXPECT_EQ(out.left.back(), 0.0f);
		const usize calls = stage.Get(gain).positions.size();
		stage.Render(2560);
		EXPECT_EQ(stage.Get(gain).positions.size(), calls);
		stage.SetMute(track, false);
		stage.Update();
		out = stage.Render(1024);
		for (usize i = 1; i < out.GetFrames(); ++i)
			ASSERT_LT(std::abs(out.left[i] - out.left[i - 1]), 0.003f) << i;
		EXPECT_EQ(out.left.back(), 0.5f);
	}

	TEST(Mix, UnmutedTrackFadesInBehindLatency) {
		for (const bool own : {false, true}) {
			Desk stage;
			const TrackID track = stage.AddSource("A", 0.5);
			stage.AddPlugin(own ? track : stage.AddSource("Late", 0.0), "Gain", 2048);
			stage.SetMute(track, true);
			stage.Update();
			stage.Play();
			stage.Render(4096);
			stage.SetMute(track, false);
			stage.Hear(4096);
			EXPECT_LT(GetSteepest(stage.heard), 0.003) << own;
			EXPECT_EQ(stage.heard.back(), 0.5f) << own;
		}
	}

	TEST(Mix, UnmutedGroupFadesInBehindLatency) {
		Desk stage;
		const TrackID kick = stage.AddSource("Kick", 0.5);
		const TrackID group = stage.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {kick}); });
		stage.AddPlugin(group, "Gain", 2048);
		const TrackID bass = stage.AddSource("Bass", 0.0);
		stage.Listen(stage.song.AddDevice(bass, "AutoSidechain"), kick);
		stage.SetMute(group, true);
		stage.Update();
		stage.Play();
		stage.Render(4096);
		stage.SetMute(group, false);
		stage.Hear(4096);
		EXPECT_LT(GetSteepest(stage.heard), 0.003);
		EXPECT_EQ(stage.heard.back(), 0.5f);
	}

	TEST(Mix, NewTrackFadesIn) {
		Desk stage;
		stage.AddSource("A", 0.25);
		stage.Update();
		stage.Play();
		stage.Hear(1024);
		stage.AddSource("B", 0.5);
		stage.Hear(1024);
		EXPECT_LT(GetSteepest(stage.heard), 0.003);
		EXPECT_EQ(stage.heard.back(), 0.75f);
	}

	TEST(Mix, DeletedTrackFadesOut) {
		Desk stage;
		stage.AddSource("A", 0.25);
		const TrackID track = stage.AddSource("B", 0.5);
		stage.Update();
		stage.Play();
		stage.Hear(1024);
		stage.song.Apply([&](Draft& draft) { edits::RemoveTracks(draft, {track}); });
		stage.Hear(1024);
		EXPECT_LT(GetSteepest(stage.heard), 0.003);
		EXPECT_EQ(stage.heard.back(), 0.25f);
	}

	TEST(Mix, MutedMasterIsSilent) {
		Desk stage;
		stage.AddSource("A", 0.5);
		stage.Update();
		stage.Play();
		stage.Hear(1024);
		stage.SetMute(stage.song.project->master->id, true);
		stage.Hear(1024);
		EXPECT_LT(GetSteepest(stage.heard), 0.005);
		EXPECT_EQ(GetPeak(stage.heard, 1024 + 256), 0.0);
	}

	TEST(Mix, UnmutedTrackJoinsNotes) {
		Desk stage;
		const TrackID track = stage.song.AddTrack("Lead");
		const DeviceID synth = stage.AddPlugin(track, "Tone");
		stage.song.AddMIDI(track, 0.0, 8.0, {MakeNote(0.0, 4.0)});
		stage.SetMute(track, true);
		stage.Update();
		stage.Play();
		EXPECT_EQ(GetPeak(stage.Render(2560).left), 0.0);
		stage.SetMute(track, false);
		stage.Update();
		EXPECT_EQ(stage.Render(1024).left.back(), 0.1f);
		stage.Render(4 * kBeat);
		EXPECT_EQ(stage.Get(synth).GetHeldCount(), 0u);
	}

	TEST(Mix, MutedTrackFeedsSidechain) {
		Desk stage;
		const TrackID kick = stage.AddSource("Kick", 0.3);
		const TrackID bass = stage.AddSource("Bass", 0.1);
		const DeviceID ear = stage.AddPlugin(bass, "Listen");
		stage.Listen(ear, kick);
		EXPECT_NEAR(stage.Measure(), 0.6, 1e-6);
		stage.SetMute(kick, true);
		EXPECT_NEAR(stage.Measure(), 0.3, 1e-6);
		stage.SetMute(kick, false);
		stage.SetSolo(bass, true);
		EXPECT_NEAR(stage.Measure(), 0.3, 1e-6);
	}

	TEST(Mix, SilencedGroupFeedsSidechain) {
		Desk stage;
		const TrackID a = stage.AddSource("A", 0.1);
		const TrackID b = stage.AddSource("B", 0.2);
		const TrackID group = stage.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {a, b}); });
		const TrackID bass = stage.AddSource("Bass", 0.4);
		stage.Listen(stage.AddPlugin(bass, "Listen"), group);
		stage.SetSolo(bass, true);
		EXPECT_NEAR(stage.Measure(), 0.3, 1e-6);
	}

	TEST(Mix, TrackRenderIgnoresMuteAndSolo) {
		Desk stage;
		const TrackID a = stage.AddSource("A", 0.1);
		const TrackID b = stage.AddSource("B", 0.2);
		const TrackID c = stage.AddSource("C", 0.4);
		const TrackID group = stage.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {a, b}); });
		stage.SetMute(a, true);
		stage.SetMute(group, true);
		stage.SetSolo(c, true);
		stage.options.scope = group;
		EXPECT_NEAR(stage.Measure(), 0.2, 1e-6);
		stage.options.scope = a;
		EXPECT_NEAR(stage.Measure(), 0.1, 1e-6);
	}

	TEST(Mix, TrackRenderUsesOutsideModulators) {
		Desk stage;
		const TrackID bass = stage.AddSource("Bass", 0.5);
		const DeviceID gain = stage.AddPlugin(bass, "Gain");
		stage.SetParam(gain, 0, 1.0);
		const DeviceID first = stage.song.AddDevice(stage.song.AddTrack("First"), "Modulator");
		const DeviceID second = stage.song.AddDevice(stage.song.AddTrack("Second"), "Modulator");
		stage.SetParam(first, modulator::Depth, 0.0);
		stage.song.Apply([&](Draft& draft) {
			edits::AddTarget(draft, first, {gain, 0, "Gain"}, 0.0, 1.0);
			edits::AddTarget(draft, second, {first, modulator::Offset, "Offset"}, 50.0, 50.0);
		});
		EXPECT_EQ(stage.Measure(), 0.25);
		stage.options.scope = bass;
		EXPECT_EQ(stage.Measure(), 0.25);
	}

	TEST(Mix, TrackRenderHearsParents) {
		for (const bool master : {false, true}) {
			Desk stage;
			const TrackID kick = stage.AddSource("Kick", 0.25);
			stage.AddPlugin(kick, "Gain", 700);
			const TrackID bass = stage.song.AddTrack("Bass");
			const TrackID group = stage.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {kick, bass}); });
			stage.Listen(stage.AddPlugin(bass, "Listen"), master ? stage.song.project->master->id : group);
			stage.SetParam(stage.AddPlugin(bass, "Gain"), 0, 0.5);
			stage.Update();
			stage.Play();
			EXPECT_NEAR(stage.Render(65536).left.back(), 0.5, 1e-6) << "the song, master " << master;
			stage.options.scope = bass;
			stage.Update();
			EXPECT_EQ(stage.latency, 700u) << "master " << master;
			stage.Play();
			EXPECT_NEAR(stage.Render(65536).left.back(), 0.25, 1e-6) << "the track, master " << master;
		}
	}

	TEST(Mix, CompensatesTrackLatency) {
		Desk stage;
		const TrackID late = stage.AddClick("Late");
		stage.AddPlugin(late, "Gain", 1000);
		stage.AddPlugin(late, "Gain", 777);
		stage.AddClick("Direct");
		stage.Update();
		EXPECT_EQ(stage.latency, 1777u);
		stage.Play();
		const Stereo out = stage.Render(2 * kBeat);
		for (usize i = 0; i < out.GetFrames(); ++i)
			ASSERT_EQ(out.left[i], i == kBeat + 1777 ? 1.0f : 0.0f) << i;
	}

	TEST(Mix, CompensatesLatencyInGroups) {
		Desk stage;
		const TrackID late = stage.AddClick("Late");
		stage.AddPlugin(late, "Gain", 500);
		const TrackID direct = stage.AddClick("Direct");
		const TrackID group = stage.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {late, direct}); });
		stage.AddPlugin(group, "Gain", 300);
		stage.AddClick("Outside");
		stage.SetParam(stage.song.project->master->id, (ParamKey)MixerParam::Volume, -6.0);
		stage.AddPlugin(stage.song.project->master->id, "Gain", 50);
		stage.Update();
		EXPECT_EQ(stage.latency, 850u);
		stage.Play();
		const Stereo out = stage.Render(2 * kBeat);
		for (usize i = 0; i < out.GetFrames(); ++i)
			ASSERT_NEAR(out.left[i], i == kBeat + 850 ? 1.5 * dsp::DbToGain(-6.0) : 0.0, 1e-6) << i;
	}

	TEST(Mix, CompensatesSidechainLatency) {
		for (const auto& [source, before] : {std::pair(900u, 0u), std::pair(0u, 900u), std::pair(300u, 700u), std::pair(0u, 0u)}) {
			Desk stage;
			const TrackID kick = stage.AddClick("Kick");
			if (source > 0)
				stage.AddPlugin(kick, "Gain", source);
			const TrackID bass = stage.song.AddTrack("Bass");
			if (before > 0)
				stage.AddPlugin(bass, "Gain", before);
			stage.Listen(stage.AddPlugin(bass, "Listen"), kick);
			stage.Update();
			EXPECT_EQ(stage.latency, std::max(source, before));
			stage.Play();
			const Stereo out = stage.Render(2 * kBeat);
			for (usize i = 0; i < out.GetFrames(); ++i)
				ASSERT_EQ(out.left[i], i == kBeat + stage.latency ? 1.0f : 0.0f) << i << " with " << source << " and " << before;
		}
	}

	TEST(Mix, SidechainLoopUsesPreviousBlock) {
		Desk stage;
		const TrackID a = stage.AddClick("A");
		const TrackID b = stage.AddClick("B");
		stage.Listen(stage.AddPlugin(a, "Listen"), b);
		const DeviceID second = stage.AddPlugin(b, "Listen");
		stage.Listen(second, a);
		stage.SetMute(a, true);
		stage.Update();
		stage.Play();
		EXPECT_EQ(GetPeak(stage.Render(2 * kBeat).left), 0.0);
		Desk nested;
		const TrackID child = nested.AddClick("Child");
		const TrackID group = nested.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {child}); });
		const TrackID other = nested.song.AddTrack("Other");
		nested.song.Apply([&](Draft& draft) { edits::MoveTracks(draft, {other}, group, edits::DropSide::Inside); });
		nested.Listen(nested.AddPlugin(other, "Listen"), group);
		nested.Update();
		nested.Play();
		const Stereo out = nested.Render(2 * kBeat);
		EXPECT_EQ(out.left[kBeat], 0.5f);
		EXPECT_EQ(out.left[kBeat + 256], 0.5f);
	}

	TEST(Mix, PluginTimeIncludesLatency) {
		Desk stage;
		const TrackID track = stage.AddClick("A");
		stage.AddPlugin(track, "Gain", 1000);
		const DeviceID second = stage.AddPlugin(track, "Gain");
		stage.Update();
		stage.Play(0.5);
		stage.Render(4 * 256);
		const std::vector<PlayState>& positions = stage.Get(second).positions;
		ASSERT_EQ(positions.size(), 5u);
		EXPECT_FALSE(positions[3].playing);
		EXPECT_TRUE(positions[4].playing);
		EXPECT_TRUE(positions[4].jumped);
		EXPECT_EQ(positions[4].frame, 12000);
		EXPECT_EQ(positions[4].clock, positions[0].clock + 1000);
	}

	TEST(Mix, LatencyChangeRealignsTracks) {
		Desk stage;
		const TrackID late = stage.AddSource("Late", 0.25);
		const DeviceID device = stage.AddPlugin(late, "Gain", 0);
		stage.AddSource("Direct", 0.25);
		stage.Update();
		stage.Play();
		stage.Render(8192);
		for (const u32 latency : {3000u, 100u, 5000u, 0u}) {
			stage.Get(device).latency = latency;
			stage.Update();
			EXPECT_EQ(stage.latency, latency);
			stage.Render(16384);
			EXPECT_EQ(stage.Render(256).left.back(), 0.5f);
		}
	}

	TEST(Mix, BypassKeepsLatency) {
		Desk stage;
		const TrackID track = stage.AddSource("A", 0.25);
		const DeviceID gain = stage.AddPlugin(track, "Gain", 640);
		stage.SetParam(gain, 0, 0.5);
		EXPECT_EQ(stage.Measure(), 0.125);
		stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {gain}, false); });
		stage.Update();
		EXPECT_EQ(stage.latency, 640u);
		Stereo out = stage.Render(1024);
		EXPECT_EQ(out.left.back(), 0.25f);
		for (usize i = 1; i < out.GetFrames(); ++i)
			ASSERT_LT(std::abs(out.left[i] - out.left[i - 1]), 0.002f) << i;
		const usize calls = stage.Get(gain).positions.size();
		stage.Render(1024);
		EXPECT_EQ(stage.Get(gain).positions.size(), calls);
		stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {gain}, true); });
		stage.Update();
		EXPECT_EQ(stage.Render(2048).left.back(), 0.125f);
	}

	TEST(Mix, DeviceSwitchesDontClick) {
		for (const u32 latency : {0u, 100u, 3000u}) {
			Desk stage;
			const TrackID track = stage.AddSource("A", 0.5);
			stage.AddSource("Other", 0.125);
			stage.Update();
			stage.Play();
			stage.Hear(1024);
			const DeviceID gain = stage.AddPlugin(track, "Gain", latency);
			stage.SetParam(gain, 0, 0.5);
			stage.Hear(8192);
			EXPECT_EQ(stage.heard.back(), 0.375f) << "inserted, latency " << latency;
			for (const bool on : {false, true}) {
				stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {gain}, on); });
				stage.Hear(8192);
				EXPECT_EQ(stage.heard.back(), on ? 0.375f : 0.625f) << "latency " << latency;
			}
			stage.song.Apply([&](Draft& draft) { edits::RemoveDevices(draft, {gain}); });
			stage.Hear(8192);
			EXPECT_EQ(stage.heard.back(), 0.625f) << "deleted, latency " << latency;
			EXPECT_LT(GetSteepest(stage.heard), 0.003) << "latency " << latency;
			EXPECT_GE(*std::min_element(stage.heard.begin(), stage.heard.end()), 0.3749f) << "latency " << latency;
		}
	}

	TEST(Mix, MissingPluginPassesAudio) {
		Desk stage;
		const TrackID track = stage.AddSource("A", 0.25);
		const DeviceID device = stage.AddPlugin(track, "Gain");
		stage.SetParam(device, 0, 0.0);
		const std::shared_ptr<TestPlugin> plugin = stage.plugins[device];
		stage.plugins.erase(device);
		EXPECT_EQ(stage.Measure(), 0.25);
		stage.plugins[device] = plugin;
		EXPECT_EQ(stage.Measure(), 0.0);
	}

	TEST(Mix, BrokenPluginOnlySilencesItself) {
		Desk stage;
		const TrackID broken = stage.AddSource("A", 0.25);
		const DeviceID device = stage.AddPlugin(broken, "Broken");
		stage.AddSource("B", 0.125);
		EXPECT_EQ(stage.Measure(), 0.125);
		EXPECT_GT(stage.renderer.GetFaults(), 0u);
		EXPECT_GT(stage.Get(device).resets, 1u);
	}

	TEST(Mix, PluginNotesReachNextDevices) {
		Desk stage;
		const TrackID track = stage.song.AddTrack("Lead");
		const DeviceID before = stage.AddPlugin(track, "Tone");
		stage.AddPlugin(track, "Gain", 100);
		const DeviceID octave = stage.AddPlugin(track, "Octave");
		const DeviceID behind = stage.AddPlugin(track, "Tone", 50);
		stage.song.Apply([&](Draft& draft) { draft.EditDevice(octave)->GetPlugin()->makesNotes = true; });
		stage.song.AddMIDI(track, 0.0, 4.0, {MakeNote(0.0, 0.5, 60), MakeNote(1.25, 2.0, 64)});
		stage.Update();
		stage.Play();
		stage.Render(kBeat);
		EXPECT_EQ(stage.Get(before).Describe(), "60 on 0, 60 off 12000");
		EXPECT_EQ(stage.Get(behind).Describe(), "72 on 0, 72 off 12000");
		stage.Render(kBeat / 2);
		EXPECT_EQ(stage.Get(behind).GetHeldCount(), 1u);
		stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {octave}, false); });
		stage.Update();
		stage.Render(256);
		EXPECT_EQ(stage.Get(behind).GetHeldCount(), 0u);
		stage.Play(0.0);
		stage.Render(256);
		EXPECT_EQ(stage.Get(behind).events.back().event.data1, 60);
	}

	TEST(Mix, RackSumsChains) {
		Desk stage;
		const TrackID track = stage.AddSource("A", 0.1);
		const auto [rack, chains] = stage.AddRack(track, 1);
		EXPECT_NEAR(stage.Measure(), 0.1, 1e-6);
		stage.SetParam(stage.AddPlugin(chains[0], "Gain"), 0, 0.5);
		const ChainID second = stage.song.Apply([&](Draft& draft) { return edits::AddChain(draft, rack, "Second"); });
		EXPECT_NEAR(stage.Measure(), 0.15, 1e-6);
		stage.SetParam(second, (ParamKey)MixerParam::Volume, -6.0);
		const f64 quiet = 0.1 * dsp::DbToGain(-6.0);
		EXPECT_NEAR(stage.Measure(), 0.05 + quiet, 1e-6);
		stage.song.Apply([&](Draft& draft) { draft.EditChain(chains[0])->mixer.mute = true; });
		EXPECT_NEAR(stage.Measure(), quiet, 1e-6);
		stage.song.Apply([&](Draft& draft) { draft.EditChain(chains[0])->mixer.solo = true; });
		EXPECT_NEAR(stage.Measure(), 0.05, 1e-6);
		stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {rack}, false); });
		EXPECT_NEAR(stage.Measure(), 0.1, 1e-6);
	}

	TEST(Mix, CompensatesChainLatency) {
		Desk stage;
		const TrackID track = stage.AddClick("A");
		stage.SetParam(track, (ParamKey)MixerParam::Volume, -12.0);
		const ChainID late = stage.AddRack(track, 2).chains[0];
		stage.AddPlugin(stage.AddRack(late, 2).chains[1], "Gain", 400);
		stage.AddPlugin(late, "Gain", 250);
		stage.Update();
		EXPECT_EQ(stage.latency, 650u);
		stage.Play();
		const Stereo out = stage.Render(2 * kBeat);
		for (usize i = 0; i < out.GetFrames(); ++i)
			ASSERT_NEAR(out.left[i], i == kBeat + 650 ? 1.5 * dsp::DbToGain(-12.0) : 0.0, 1e-6) << i;
	}

	TEST(Mix, ChainsOnlyShareInputNotes) {
		Desk stage;
		const TrackID track = stage.song.AddTrack("Lead");
		const std::vector<ChainID> chains = stage.AddRack(track, 2).chains;
		const DeviceID octave = stage.AddPlugin(chains[0], "Octave");
		stage.song.Apply([&](Draft& draft) { draft.EditDevice(octave)->GetPlugin()->makesNotes = true; });
		const DeviceID high = stage.AddPlugin(chains[0], "Tone");
		const DeviceID parallel = stage.AddPlugin(chains[1], "Tone");
		const DeviceID behind = stage.AddPlugin(track, "Tone");
		stage.song.AddMIDI(track, 0.0, 4.0, {MakeNote(0.0, 0.5, 60)});
		stage.Update();
		stage.Play();
		stage.Render(kBeat);
		EXPECT_EQ(stage.Get(high).Describe(), "72 on 0, 72 off 12000");
		EXPECT_EQ(stage.Get(parallel).Describe(), "60 on 0, 60 off 12000");
		EXPECT_EQ(stage.Get(behind).Describe(), "60 on 0, 60 off 12000");
	}

	TEST(Mix, MutedChainSleeps) {
		Desk stage;
		const TrackID track = stage.song.AddTrack("Lead");
		const ChainID chain = stage.AddRack(track, 1).chains[0];
		const DeviceID synth = stage.AddPlugin(chain, "Tone");
		stage.song.AddMIDI(track, 0.0, 4.0, {MakeNote(0.0, 1.0, 60)});
		stage.Update();
		stage.Play();
		stage.Render(1024);
		EXPECT_EQ(stage.Get(synth).GetHeldCount(), 1u);
		stage.song.Apply([&](Draft& draft) { draft.EditChain(chain)->mixer.mute = true; });
		stage.Update();
		EXPECT_EQ(stage.Render(2 * kBeat).left.back(), 0.0f);
		stage.song.Apply([&](Draft& draft) { draft.EditChain(chain)->mixer.mute = false; });
		stage.Update();
		EXPECT_EQ(stage.Render(1024).left.back(), 0.0f);
		EXPECT_EQ(stage.Get(synth).GetHeldCount(), 0u);
	}

	TEST(Mix, ChainSwitchesDontClick) {
		Desk stage;
		const TrackID track = stage.AddSource("A", 0.25);
		const auto [rack, chains] = stage.AddRack(track, 3);
		stage.AddPlugin(chains[1], "Gain", 3000);
		stage.song.Apply([&](Draft& draft) { draft.EditChain(chains[2])->mixer.mute = true; });
		stage.Update();
		stage.Play();
		stage.Render(8192);
		stage.Hear(1024);
		EXPECT_EQ(stage.heard.back(), 0.5f);
		stage.song.Apply([&](Draft& draft) { draft.EditChain(chains[2])->mixer.mute = false; });
		stage.Hear(8192);
		EXPECT_EQ(stage.heard.back(), 0.75f);
		stage.song.Apply([&](Draft& draft) { edits::RemoveChain(draft, chains[2]); });
		stage.Hear(1024);
		EXPECT_EQ(stage.heard.back(), 0.5f);
		EXPECT_LT(GetSteepest(stage.heard), 0.003);
	}

	TEST(Mix, GroupingDoesntChangeSamples) {
		const auto play = [](bool edit) {
			Desk stage;
			std::mt19937 random(3);
			stage.SetSample(MakeSignal(480000, [&](usize) { return (random() % 1000) / 2000.0 - 0.25; }));
			const TrackID a = stage.song.AddTrack("A");
			const TrackID b = stage.song.AddTrack("B");
			stage.AddClip(a, "C:/test.wav");
			stage.AddClip(b, "C:/test.wav");
			const DeviceID gain = stage.AddPlugin(a, "Gain");
			stage.SetParam(gain, 0, 0.5);
			stage.Update();
			stage.Play();
			TrackID group;
			DeviceID rack;
			for (u32 step = 0; step < 5; ++step) {
				if (edit && step == 1)
					group = stage.song.Apply([&](Draft& draft) { return edits::GroupTracks(draft, {a, b}); });
				if (edit && step == 2)
					rack = stage.song.Apply([&](Draft& draft) { return edits::GroupDevices(draft, {gain}); });
				if (edit && step == 3)
					stage.song.Apply([&](Draft& draft) { edits::UngroupRack(draft, rack); });
				if (edit && step == 4)
					stage.song.Apply([&](Draft& draft) { edits::UngroupTrack(draft, group); });
				stage.Hear(1024);
			}
			return stage.heard;
		};
		EXPECT_EQ(play(false), play(true));
	}

	TEST(Mix, BurstsUseMoreThreads) {
		const std::function<bool(const PlayState&)> kinds[] = {
			[](const PlayState& play) { return play.clock / kBlockFrames % 64 == 0; },
			[](const PlayState& play) { return play.jumped; },
		};
		for (usize kind = 0; kind < std::size(kinds); ++kind) {
			Desk stage(3);
			ThreadLog log;
			for (u32 i = 0; i < 8; ++i) {
				stage.Get(stage.AddPlugin(stage.song.AddTrack(), "Gain")).watch = [&](const PlayState& play) {
					if (kinds[kind](play))
						log.WorkFor(std::chrono::milliseconds(1));
				};
			}
			stage.Update();
			for (u32 i = 0; i < 10 && log.threads.size() < 2; ++i) {
				stage.Play();
				stage.Render(2048 * kBlockFrames);
			}
			EXPECT_GT(log.threads.size(), 1u) << "kind " << kind;
		}
	}

	TEST(Mix, ThreadsDontChangeSamples) {
		const auto play = [](u32 threads) {
			Desk stage(threads);
			std::mt19937 random(3);
			stage.SetSample(MakeSignal(480000, [&](usize) { return (random() % 1000) / 2000.0 - 0.25; }));
			std::vector<TrackID> tracks;
			for (u32 i = 0; i < 24; ++i) {
				const TrackID track = stage.song.AddTrack();
				tracks.push_back(track);
				stage.AddClip(track, "C:/test.wav");
				stage.SetParam(track, (ParamKey)MixerParam::Volume, -24.0);
				const DeviceID eq = stage.song.AddDevice(track, "EQEight");
				stage.SetParam(eq, eqeight::BandParam(0, 3, eqeight::Gain), (f64)i / 2.0 - 6.0);
				stage.AddPlugin(track, "Gain", i * 37);
				if (i % 5 == 4)
					stage.song.Apply([&](Draft& draft) { edits::GroupTracks(draft, {tracks[i], tracks[i - 1]}); });
				if (i % 3 == 2)
					stage.Listen(stage.song.AddDevice(track, "AutoSidechain"), tracks[random() % i]);
			}
			stage.options.offline = true;
			stage.Update();
			stage.Play();
			return stage.Render(48000);
		};
		const Stereo one = play(0);
		const Stereo many = play(7);
		EXPECT_GT(GetPeak(one.left), 0.05);
		EXPECT_EQ(one.left, many.left);
		EXPECT_EQ(one.right, many.right);
	}
}
