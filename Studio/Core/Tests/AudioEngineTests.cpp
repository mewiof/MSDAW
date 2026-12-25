#include "Stage.h"

#include "Engine/AudioEngine.h"
#include "Media/Decoder.h"

#include <filesystem>
#include <thread>

namespace daw::test {
	namespace {
		struct Desk {
			explicit Desk(u32 threads = 0) : engine(MakeSources(), threads) {}

			Song song;
			std::map<std::string, Ref<Sample>> samples;
			std::map<DeviceID, std::shared_ptr<TestPlugin>> plugins;
			std::vector<std::pair<f64, bool>> prepared;
			AudioEngine engine;
			f64 seconds = 100.0;
			Stereo heard;

			TrackID AddClip(const std::string& name, Stereo audio) {
				const std::string path = "C:/" + name + ".wav";
				AudioClip clip;
				clip.path = path;
				clip.length = (f64)audio.GetFrames() / 48000.0;
				clip.fileLength = clip.length;
				samples[path] = MakeSample(std::move(audio));
				const TrackID track = song.AddTrack(name);
				song.Apply([&](Draft& draft) { return edits::AddAudioClip(draft, track, 0.0, clip, name); });
				return track;
			}
			static Ref<Sample> MakeSample(Stereo audio) {
				auto sample = std::make_shared<Sample>();
				sample->left = std::move(audio.left);
				sample->right = std::move(audio.right);
				return sample;
			}
			DeviceID AddPlugin(TrackID track, const std::string& kind, u32 latency = 0) {
				const Ref<Device> device = MakePluginDevice({});
				song.Apply([&](Draft& draft) { edits::InsertDevice(draft, track, 1000, device); });
				plugins[device->id] = std::make_shared<TestPlugin>(kind);
				plugins[device->id]->latency = latency;
				return device->id;
			}

			void PlayDevice(u32 frames) {
				Stereo out(frames);
				engine.Render(out.left.data(), out.right.data(), frames);
				heard.left.insert(heard.left.end(), out.left.begin(), out.left.end());
				heard.right.insert(heard.right.end(), out.right.begin(), out.right.end());
			}
			void Tick() {
				PlayDevice(480);
				seconds += 0.01;
				engine.Update(song.project, seconds);
			}
			void Run(f64 duration) {
				for (u32 i = 0; i < (u32)std::lround(duration * 100.0); ++i)
					Tick();
			}
		private:
			PlanCompiler::Sources MakeSources() {
				PlanCompiler::Sources sources;
				sources.plugin = [this](const Device& device) -> std::shared_ptr<Processor> {
					const auto found = plugins.find(device.id);
					return found != plugins.end() ? found->second : nullptr;
				};
				sources.sample = [this](const std::string& path) -> Ref<Sample> {
					const auto found = samples.find(path);
					return found != samples.end() ? found->second : nullptr;
				};
				sources.prepare = [this](f64 rate, bool offline) { prepared.push_back({rate, offline}); };
				return sources;
			}
		};

		std::filesystem::path GetExportPath() {
			return std::filesystem::temp_directory_path() / "MSDAWExportTest.wav";
		}

		Sample ReadExport() {
			Sample sample;
			EXPECT_TRUE(LoadSample(GetExportPath(), sample).ok);
			std::filesystem::remove(GetExportPath());
			return sample;
		}

		Status FinishExport(AudioEngine& engine) {
			while (!engine.GetExport()->IsDone())
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			return engine.FinishExport();
		}
	}

	TEST(AudioEngine, PlayheadIncludesLatency) {
		Desk desk;
		desk.AddPlugin(desk.song.AddTrack(), "Gain", 2400);
		desk.engine.SetOutputLatency(960);
		desk.Run(0.5);
		desk.engine.Play(4.0);
		const usize started = desk.heard.GetFrames();
		f64 before = desk.engine.GetBeat();
		EXPECT_EQ(before, 4.0);
		f64 device = desk.seconds;
		for (u32 i = 0; i < 1000; ++i) {
			desk.seconds += 0.0069;
			while (device + 0.01 <= desk.seconds) {
				device += 0.01;
				desk.PlayDevice(480);
			}
			desk.engine.Update(desk.song.project, desk.seconds);
			const f64 beat = desk.engine.GetBeat();
			ASSERT_GE(beat, before);
			ASSERT_LT(beat - before, 0.0069 * 2.0 * 1.6) << "frame " << i;
			before = beat;
		}
		const f64 rendered = (f64)(desk.heard.GetFrames() - started);
		EXPECT_NEAR(before, 4.0 + (rendered - 3360.0) / 24000.0, 0.02);
	}

	TEST(AudioEngine, StopMovesToGivenBeat) {
		Desk desk;
		desk.Run(0.1);
		desk.engine.Play(2.0);
		desk.Run(1.0);
		EXPECT_NEAR(desk.engine.GetBeat(), 4.0, 0.05);
		desk.engine.Stop(2.0);
		EXPECT_FALSE(desk.engine.IsPlaying());
		EXPECT_EQ(desk.engine.GetBeat(), 2.0);
		desk.Run(0.1);
		EXPECT_EQ(desk.engine.GetBeat(), 2.0);
		desk.engine.Play(2.0);
		desk.Run(0.5);
		desk.engine.Stop(7.0);
		desk.engine.Play(7.0);
		desk.engine.Update(desk.song.project, desk.seconds);
		EXPECT_EQ(desk.engine.GetBeat(), 7.0);
	}

	TEST(AudioEngine, SeekShowsWhenAudible) {
		Desk desk;
		desk.AddPlugin(desk.song.AddTrack(), "Gain", 9600);
		desk.Run(0.1);
		desk.engine.Play(0.0);
		desk.Run(1.0);
		desk.engine.Seek(20.0);
		desk.Run(0.1);
		EXPECT_LT(desk.engine.GetBeat(), 3.0);
		desk.Run(0.3);
		EXPECT_NEAR(desk.engine.GetBeat(), 20.4, 0.05);
	}

	TEST(AudioEngine, PlayheadStaysInLoop) {
		Desk desk;
		desk.engine.SetLoop(true, 1.0, 1.5);
		desk.Run(0.1);
		desk.engine.Play(1.0);
		f64 highest = 0.0;
		for (u32 i = 0; i < 200; ++i) {
			desk.Tick();
			highest = std::max(highest, desk.engine.GetBeat());
			ASSERT_GE(desk.engine.GetBeat(), 1.0);
			ASSERT_LT(desk.engine.GetBeat(), 1.501);
		}
		EXPECT_GT(highest, 1.4);
	}

	TEST(AudioEngine, TempoChangeKeepsPlayhead) {
		Desk desk;
		desk.Run(0.1);
		desk.engine.Play(0.0);
		desk.Run(5.0);
		f64 before = desk.engine.GetBeat();
		for (u32 i = 0; i < 50; ++i) {
			desk.song.Apply([&](Draft& draft) { draft.EditProject().bpm = 120.0 + i * 2.0; });
			desk.Tick();
			const f64 beat = desk.engine.GetBeat();
			ASSERT_GE(beat, before - 1e-6) << i;
			ASSERT_LT(beat - before, 0.06) << i;
			before = beat;
		}
	}

	TEST(AudioEngine, MarkerMovesWithoutDevice) {
		Desk desk;
		desk.engine.Seek(3.0);
		desk.engine.Update(desk.song.project, 1.0);
		EXPECT_EQ(desk.engine.GetBeat(), 3.0);
		desk.engine.Play(5.0);
		desk.engine.Update(desk.song.project, 2.0);
		desk.engine.Update(desk.song.project, 3.0);
		EXPECT_EQ(desk.engine.GetBeat(), 5.0);
	}

	TEST(AudioEngine, MissedJumpIsCorrected) {
		Desk desk;
		desk.engine.SetLoop(true, 0.0, 0.01);
		desk.Run(0.1);
		desk.engine.Play(0.0);
		desk.PlayDevice(480000);
		desk.engine.SetLoop(false, 0.0, 0.01);
		desk.engine.Update(desk.song.project, desk.seconds + 10.0);
		desk.seconds += 10.0;
		desk.Run(1.0);
		EXPECT_NEAR(desk.engine.GetBeat(), 2.0, 0.06);
	}

	TEST(AudioEngine, OverridesEndAtNextStart) {
		Desk desk;
		const TrackID track = desk.song.AddTrack();
		const ParamRef pan = {track, (ParamKey)MixerParam::Pan, "Pan"};
		desk.song.Apply([&](Draft& draft) { edits::AddPoint(draft, pan, 0.0, -0.5); });
		desk.Run(0.1);
		EXPECT_EQ(desk.engine.GetDriven(pan), -0.5);
		desk.engine.Override(pan);
		desk.Run(0.1);
		EXPECT_FALSE(desk.engine.GetDriven(pan));
		EXPECT_TRUE(desk.engine.HasOverrides());
		desk.engine.Play(0.0);
		desk.Run(0.1);
		EXPECT_EQ(desk.engine.GetDriven(pan), -0.5);
		EXPECT_FALSE(desk.engine.HasOverrides());
	}

	TEST(AudioEngine, KeyReleaseReachesStartedTrack) {
		Desk desk;
		const TrackID a = desk.song.AddTrack("A");
		const TrackID b = desk.song.AddTrack("B");
		const DeviceID first = desk.AddPlugin(a, "Tone");
		const DeviceID second = desk.AddPlugin(b, "Tone");
		desk.Run(0.1);
		desk.engine.NoteOn(a, 60, 100);
		desk.engine.NoteOn(a, 62, 100);
		desk.Tick();
		EXPECT_EQ(desk.plugins[first]->GetHeldCount(), 2u);
		desk.engine.NoteOn(b, 60, 100);
		desk.Tick();
		EXPECT_EQ(desk.plugins[first]->GetHeldCount(), 1u);
		EXPECT_EQ(desk.plugins[second]->GetHeldCount(), 1u);
		desk.engine.NoteOff(62);
		desk.engine.NoteOff(60);
		desk.engine.NoteOff(60);
		desk.Tick();
		EXPECT_EQ(desk.plugins[first]->GetHeldCount(), 0u);
		EXPECT_EQ(desk.plugins[second]->GetHeldCount(), 0u);
		desk.engine.NoteOn(a, 60, 100);
		desk.engine.SendController(a, {0, 0xB0, 1, 64, -1});
		desk.engine.ReleaseNotes();
		desk.Run(0.05);
		EXPECT_EQ(desk.plugins[first]->GetHeldCount(), 0u);
		EXPECT_EQ(desk.plugins[first]->strayEnds, 0u);
		EXPECT_NE(desk.plugins[first]->Describe().find("1 other"), std::string::npos);
	}

	TEST(AudioEngine, FullQueueKeepsLaterCommands) {
		Desk desk;
		const TrackID keys = desk.song.AddTrack("Keys");
		const DeviceID synth = desk.AddPlugin(keys, "Tone");
		desk.song.Apply([&](Draft& draft) { edits::SetParam(draft, {synth, 0, {}}, 1.0); });
		desk.Run(0.1);
		for (const bool values : {false, true}) {
			desk.engine.Play(2.0);
			desk.engine.NoteOn(keys, 60, 100);
			desk.Run(0.1);
			EXPECT_EQ(desk.plugins[synth]->GetHeldCount(), 1u);
			for (u32 i = 0; i < 3000; ++i) {
				if (values)
					desk.engine.SetApplied(synth, 0, i);
				else
					desk.engine.SendController(keys, {0, 0xB0, 1, (u8)(i % 128), -1});
			}
			desk.engine.NoteOff(60);
			desk.engine.Stop(1.0);
			desk.Run(0.2);
			EXPECT_EQ(desk.plugins[synth]->GetHeldCount(), 0u) << values;
			EXPECT_FALSE(desk.plugins[synth]->positions.back().playing) << values;
			EXPECT_NEAR(desk.plugins[synth]->positions.back().beat, 1.0, 1e-6) << values;
		}
	}

	TEST(AudioEngine, PreviewPlaysOverSong) {
		Desk desk;
		desk.AddClip("A", MakeSignal(96000, [](usize) { return 0.25; }));
		desk.Run(0.1);
		desk.engine.Play(0.0);
		desk.Run(0.1);
		desk.engine.PlayPreview(Desk::MakeSample(MakeSignal(4800, [](usize) { return 0.5; })));
		EXPECT_NE(desk.engine.GetPreview().GetSample(), nullptr);
		const usize from = desk.heard.GetFrames();
		desk.Run(0.2);
		EXPECT_EQ(desk.heard.left[from + 2400], 0.75f);
		EXPECT_EQ(desk.heard.left[from + 4900], 0.25f);
		EXPECT_EQ(desk.engine.GetPreview().GetSample(), nullptr);
		desk.engine.PlayPreview(Desk::MakeSample(MakeSignal(48000, [](usize) { return 0.5; })));
		desk.Run(0.05);
		desk.engine.GetPreview().Stop();
		const usize stopped = desk.heard.GetFrames();
		desk.Run(0.05);
		for (usize i = stopped; i < desk.heard.GetFrames(); ++i)
			ASSERT_LT(std::abs(desk.heard.left[i] - desk.heard.left[i - 1]), 0.003f) << i;
		EXPECT_EQ(desk.heard.left.back(), 0.25f);
	}

	TEST(AudioEngine, PreviewVolume) {
		Desk desk;
		desk.engine.GetPreview().SetLevel(0.5f);
		desk.engine.PlayPreview(Desk::MakeSample(MakeSignal(48000, [](usize) { return 0.5; })));
		desk.Run(0.1);
		EXPECT_EQ(desk.heard.left[100], 0.25f);
		desk.engine.GetPreview().SetLevel(1.0f);
		const usize turned = desk.heard.GetFrames();
		desk.Run(0.1);
		for (usize i = turned; i < desk.heard.GetFrames(); ++i)
			ASSERT_LT(std::abs(desk.heard.left[i] - desk.heard.left[i - 1]), 0.003f) << i;
		EXPECT_EQ(desk.heard.left.back(), 0.5f);
	}

	TEST(AudioEngine, MetronomeFollowsAudiblePosition) {
		Desk desk;
		desk.AddPlugin(desk.song.AddTrack(), "Gain", 1000);
		desk.song.Apply([](Draft& draft) { draft.EditProject().signature = {3, 4}; });
		desk.engine.SetMetronome(true);
		desk.Run(0.1);
		desk.engine.Play(0.0);
		const usize from = desk.heard.GetFrames();
		desk.Run(4.0);
		std::vector<usize> hits;
		for (usize i = from + 1; i < desk.heard.GetFrames(); ++i) {
			const bool quiet = std::all_of(desk.heard.left.begin() + (i > 2000 ? i - 2000 : 0), desk.heard.left.begin() + i, [](f32 level) { return std::abs(level) < 0.02f; });
			if (quiet && std::abs(desk.heard.left[i]) >= 0.02f)
				hits.push_back(i - from);
		}
		ASSERT_GE(hits.size(), 7u);
		for (usize i = 0; i < 7; ++i)
			EXPECT_NEAR((f64)hits[i], 1000.0 + (f64)(i * kBeat) + 200.0, 260.0) << i;
		desk.engine.SetMetronome(false);
		desk.Run(0.1);
		const usize off = desk.heard.GetFrames();
		desk.Run(1.0);
		EXPECT_LT(GetPeak(desk.heard.left, off), 1e-3);
	}

	TEST(AudioEngine, BlockSizeDoesntChangeSamples) {
		const auto play = [](const std::vector<u32>& sizes) {
			Desk desk;
			desk.AddClip("A", MakeSine(96000, 440.0, 0.9));
			desk.AddClip("B", MakeSine(96000, 880.0, 0.9));
			desk.engine.Update(desk.song.project, 0.0);
			desk.engine.Play(0.0);
			for (usize i = 0; desk.heard.GetFrames() < 30000; ++i)
				desk.PlayDevice(sizes[i % sizes.size()]);
			desk.heard.left.resize(30000);
			return desk.heard.left;
		};
		const std::vector<f32> plain = play({256});
		EXPECT_EQ(GetPeak(plain), 1.0);
		EXPECT_EQ(plain, play({480}));
		EXPECT_EQ(plain, play({1, 1000, 37, 255, 257}));
	}

	TEST(AudioEngine, HoldBlocksAudioThread) {
		Desk desk(2);
		desk.AddClip("A", MakeSine(480000, 440.0, 0.5));
		desk.engine.Update(desk.song.project, 0.0);
		std::atomic<bool> stop{false};
		std::thread audio([&] {
			f32 left[256];
			f32 right[256];
			while (!stop.load()) {
				desk.engine.Render(left, right, 256);
				std::this_thread::sleep_for(std::chrono::microseconds(500));
			}
		});
		desk.engine.Play(0.0);
		for (u32 i = 0; i < 10; ++i) {
			desk.engine.SetSampleRate(i % 2 ? 48000.0 : 44100.0);
			desk.engine.Update(desk.song.project, 0.1 * i);
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		stop.store(true);
		audio.join();
		EXPECT_EQ(desk.prepared.size(), 10u);
		EXPECT_EQ(desk.engine.GetSampleRate(), 48000.0);
	}

	TEST(AudioEngine, ExportMatchesPlaybackWithoutLatency) {
		Desk desk(3);
		const TrackID late = desk.AddClip("A", MakeSine(96000, 441.0, 0.3));
		desk.AddPlugin(late, "Gain", 1000);
		desk.AddClip("B", MakeSine(96000, 100.0, 0.3));
		desk.engine.SetMetronome(true);
		desk.engine.SetLoop(true, 0.0, 1.0);
		desk.Run(0.1);
		const DeviceID synth = desk.AddPlugin(desk.song.AddTrack(), "Tone");
		const TrackID keys = desk.song.project->tracks.back()->id;
		desk.engine.Update(desk.song.project, desk.seconds);
		desk.engine.NoteOn(keys, 60, 100);
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.format = WaveFormat::Float32;
		settings.start = 0.5;
		settings.end = 3.0;
		desk.engine.StartExport(settings);
		desk.engine.NoteOn(keys, 64, 100);
		ASSERT_TRUE(FinishExport(desk.engine).ok);
		EXPECT_EQ(desk.plugins[synth]->GetHeldCount(), 0u);
		const Sample file = ReadExport();
		ASSERT_EQ(file.GetFrames(), 60000u);
		const Stereo a = MakeSine(96000, 441.0, 0.3);
		const Stereo b = MakeSine(96000, 100.0, 0.3);
		for (usize i = 16; i < 60000; ++i)
			ASSERT_NEAR(file.left[i], a.left[12000 + i] + b.left[12000 + i], 1e-6) << i;
		EXPECT_EQ(desk.prepared, (std::vector<std::pair<f64, bool>>{{48000.0, true}, {48000.0, false}}));
		desk.heard = Stereo();
		desk.engine.SetMetronome(false);
		desk.Run(0.1);
		desk.engine.Play(0.0);
		desk.Run(0.3);
		EXPECT_NEAR(GetPeak(desk.heard.left), 0.6, 0.02);
	}

	TEST(AudioEngine, ExportsAreIdentical) {
		Desk desk(2);
		const auto set = [&](DeviceID device, std::string_view id, f64 value) {
			const ParamSpec& spec = *FindParam(*FindDeviceType(desk.song.GetDevice(device).type), id);
			desk.song.Apply([&](Draft& draft) { edits::SetParam(draft, {device, spec.key, {}}, value); });
		};
		u32 random = 1;
		const TrackID drums = desk.AddClip("Drums", MakeSignal(192000, [&](usize i) {
			random = random * 1664525 + 1013904223;
			return ((i32)random / 2147483648.0) * 0.5 * std::exp(-(f64)(i % 24000) / 4000.0);
		}));
		const TrackID keys = desk.song.AddTrack("Keys");
		desk.AddPlugin(keys, "Tone", 700);
		desk.song.AddMIDI(keys, 0.0, 8.0, {MakeNote(0.0, 3.0), MakeNote(1.0, 0.5, 64), MakeNote(3.5, 4.0, 67)});
		desk.song.Apply([&](Draft& draft) {
			Clip& clip = *draft.EditClip(draft.Get().tracks[0]->clips[0]->id);
			clip.GetAudio()->warp = {.enabled = true, .mode = WarpMode::Complex, .bpm = 97.0};
			edits::AddPoint(draft, {keys, (ParamKey)MixerParam::Volume, {}}, 0.0, -20.0);
			edits::AddPoint(draft, {keys, (ParamKey)MixerParam::Volume, {}}, 4.0, 0.0);
			edits::AddPoint(draft, {draft.Get().master->id, (ParamKey)MixerParam::BPM, {}}, 0.0, 120.0);
			edits::AddPoint(draft, {draft.Get().master->id, (ParamKey)MixerParam::BPM, {}}, 6.0, 150.0);
		});
		const DeviceID phaser = desk.song.AddDevice(drums, "Phaser");
		set(phaser, "LFO Shape", 4.0);
		set(phaser, "LFO Rate", 7.0);
		const DeviceID eq = desk.song.AddDevice(drums, "EQEight");
		set(eq, "Gain 4A", 12.0);
		const DeviceID modulator = desk.song.AddDevice(drums, "Modulator");
		set(modulator, "Shape A", 5.0);
		set(modulator, "Glide", 40.0);
		const DeviceID ducker = desk.song.AddDevice(keys, "AutoSidechain");
		const DeviceID rack = desk.song.AddDevice(keys, "Rack");
		const DeviceID crusher = desk.song.AddDevice(desk.song.GetDevice(rack).GetRack()->chains[0]->id, "BitCrusher");
		set(crusher, "Bits", 6.0);
		const DeviceID limiter = desk.song.AddDevice(desk.song.project->master->id, "Limiter");
		set(limiter, "Gain", 12.0);
		desk.song.Apply([&](Draft& draft) {
			edits::AddTarget(draft, modulator, {eq, FindParam(*FindDeviceType("EQEight"), "Freq 4A")->key, {}}, 100.0, 4000.0);
			edits::MapMacro(draft, rack, 0, {crusher, FindParam(*FindDeviceType("BitCrusher"), "Drive dB")->key, {}}, 0.0, 30.0, 0.0);
			edits::AddPoint(draft, {rack, 0, {}}, 0.0, 0.0);
			edits::AddPoint(draft, {rack, 0, {}}, 5.0, 127.0);
			edits::SetSidechainSource(draft, ducker, drums);
			edits::AddChain(draft, rack, "Dry");
		});
		desk.engine.Update(desk.song.project, desk.seconds);

		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.format = WaveFormat::Float32;
		settings.start = 1.0;
		settings.end = 7.0;
		std::vector<f32> first;
		for (u32 i = 0; i < 4; ++i) {
			if (i == 2) {
				desk.engine.Play(2.5);
				desk.Run(0.7);
			}
			desk.engine.StartExport(settings);
			ASSERT_TRUE(FinishExport(desk.engine).ok);
			const Sample file = ReadExport();
			if (i == 0)
				first = file.left;
			ASSERT_EQ(file.left.size(), first.size());
			EXPECT_GT(GetPeak(file.left), 0.3);
			usize different = 0;
			for (usize at = 0; at < first.size() && file.left[at] == first[at]; ++at)
				++different;
			EXPECT_EQ(different, first.size()) << "export " << i;
			if (i == 2)
				desk.Run(0.1);
		}
	}

	TEST(AudioEngine, ExportIncludesTail) {
		Desk desk;
		desk.AddPlugin(desk.AddClip("A", MakeSignal(24000, [](usize) { return 0.25; })), "Ring");
		desk.Run(0.1);
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.end = 1.0;
		settings.tail = 10.0;
		desk.engine.StartExport(settings);
		ASSERT_TRUE(FinishExport(desk.engine).ok);
		const Sample file = ReadExport();
		EXPECT_GT(file.left[30000], 0.01f);
		EXPECT_NEAR((f64)file.GetFrames(), 24000.0 * 3.0, 4000.0);
	}

	TEST(AudioEngine, TailExcludesLaterClips) {
		for (const f64 tail : {0.0, 10.0}) {
			Desk desk;
			desk.AddClip("A", MakeSignal(96000, [](usize i) { return i < 24000 ? 0.25 : 0.5; }));
			const TrackID next = desk.AddClip("B", MakeSignal(24000, [](usize) { return 1.0; }));
			desk.song.Apply([&](Draft& draft) { draft.EditClip(find::TrackByID(draft.Get(), next)->clips[0]->id)->start = 1.0; });
			desk.Run(0.1);
			Exporter::Settings settings;
			settings.path = GetExportPath();
			settings.format = WaveFormat::Float32;
			settings.end = 1.0;
			settings.tail = tail;
			desk.engine.StartExport(settings);
			ASSERT_TRUE(FinishExport(desk.engine).ok);
			const Sample file = ReadExport();
			EXPECT_NEAR(GetPeak(file.left), 0.25, 1e-4);
			EXPECT_NEAR((f64)file.GetFrames(), tail > 0.0 ? 48000.0 : 24000.0, 512.0);
			EXPECT_EQ(file.left[23990] > 0.2f, tail == 0.0);
		}
	}

	TEST(AudioEngine, ConstantOffsetIsNoTail) {
		Desk desk;
		desk.AddPlugin(desk.AddClip("A", MakeSignal(24000, [](usize) { return 0.25; })), "Offset");
		desk.Run(0.1);
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.end = 1.0;
		settings.tail = 10.0;
		desk.engine.StartExport(settings);
		ASSERT_TRUE(FinishExport(desk.engine).ok);
		EXPECT_NEAR((f64)ReadExport().GetFrames(), 48000.0, 512.0);
	}

	TEST(AudioEngine, ExportAtOtherSampleRate) {
		Desk desk;
		desk.AddClip("A", MakeSine(96000, 1000.0, 0.5));
		desk.Run(0.1);
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.end = 4.0;
		settings.sampleRate = 96000.0;
		desk.engine.StartExport(settings);
		ASSERT_TRUE(FinishExport(desk.engine).ok);
		const Sample file = ReadExport();
		EXPECT_EQ(file.rate, 96000u);
		ASSERT_EQ(file.GetFrames(), 192000u);
		for (usize i = 1000; i < 190000; ++i)
			ASSERT_NEAR(file.left[i], 0.5 * std::sin(dsp::kTau * 1000.0 * (f64)i / 96000.0), 1e-3) << i;
		EXPECT_EQ(desk.engine.GetSampleRate(), 48000.0);
		desk.engine.Play(0.0);
		desk.Run(0.5);
		EXPECT_NEAR(GetPeak(desk.heard.left), 0.5, 0.01);
	}

	TEST(AudioEngine, KeysDontReachExport) {
		Desk desk;
		const TrackID keys = desk.song.AddTrack("Keys");
		const DeviceID synth = desk.AddPlugin(keys, "Tone");
		desk.engine.SetInputTrack(keys);
		desk.Run(0.1);
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.end = 2.0;
		desk.engine.PlayInput(MIDIEvent::NoteOn(0, 60, 100, -1));
		desk.engine.StartExport(settings);
		desk.engine.PlayInput(MIDIEvent::NoteOn(0, 64, 100, -1));
		ASSERT_TRUE(FinishExport(desk.engine).ok);
		EXPECT_EQ(GetPeak(ReadExport().left), 0.0);
		desk.Run(0.1);
		EXPECT_EQ(desk.plugins[synth]->GetHeldCount(), 0u);
		desk.engine.PlayInput(MIDIEvent::NoteOn(0, 67, 100, -1));
		desk.Run(0.1);
		EXPECT_EQ(desk.plugins[synth]->GetHeldCount(), 1u);
	}

	TEST(AudioEngine, PluginsOnlySeePreparedRate) {
		Desk desk;
		const DeviceID gain = desk.AddPlugin(desk.AddClip("A", MakeSine(96000, 1000.0, 0.5)), "Gain");
		desk.Run(0.1);
		std::vector<PlayState>& positions = desk.plugins[gain]->positions;
		const auto check = [&](f64 rate) {
			positions.clear();
			desk.PlayDevice(4800);
			desk.Run(0.1);
			EXPECT_GT(positions.size(), 10u);
			for (const PlayState& play : positions)
				ASSERT_TRUE(play.sampleRate == rate && !play.offline) << play.sampleRate << " instead of " << rate;
		};
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.end = 1.0;
		settings.sampleRate = 96000.0;
		desk.engine.StartExport(settings);
		ASSERT_TRUE(FinishExport(desk.engine).ok);
		ReadExport();
		check(48000.0);
		desk.engine.SetSampleRate(44100.0);
		check(44100.0);
	}

	TEST(AudioEngine, ExportDoesntUseAudioThreads) {
		Desk desk(3);
		ThreadLog playing;
		ThreadLog exporting;
		for (u32 i = 0; i < 8; ++i) {
			desk.plugins[desk.AddPlugin(desk.song.AddTrack(), "Gain")]->watch = [&](const PlayState& play) {
				if (play.playing)
					(play.offline ? exporting : playing).WorkFor(std::chrono::milliseconds(1));
			};
		}
		desk.Run(0.02);
		desk.engine.Play(0.0);
		desk.Run(0.1);
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.end = 0.2;
		desk.engine.StartExport(settings);
		ASSERT_TRUE(FinishExport(desk.engine).ok);
		ReadExport();
		EXPECT_GT(playing.threads.size(), 1u);
		EXPECT_GT(exporting.threads.size(), 1u);
		for (const std::thread::id thread : exporting.threads)
			EXPECT_FALSE(playing.threads.contains(thread));
	}

	TEST(AudioEngine, CanceledExportLeavesNoFile) {
		std::filesystem::remove(GetExportPath());
		Desk desk;
		desk.AddClip("A", MakeSine(96000, 1000.0, 0.5));
		desk.Run(0.1);
		Exporter::Settings settings;
		settings.path = GetExportPath();
		settings.end = 100000.0;
		desk.engine.StartExport(settings);
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
		EXPECT_FALSE(desk.engine.FinishExport().ok);
		EXPECT_FALSE(std::filesystem::exists(GetExportPath()));
		settings.path = "Z:/nowhere/at all.wav";
		desk.engine.StartExport(settings);
		const Status failed = FinishExport(desk.engine);
		EXPECT_FALSE(failed.ok);
		EXPECT_FALSE(failed.message.empty());
	}
}
