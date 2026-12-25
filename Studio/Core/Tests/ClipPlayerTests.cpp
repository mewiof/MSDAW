#include "Stage.h"

#include <random>

namespace daw::test {
	namespace {
		struct Tape : Stage {
			using Stage::Stage;

			TrackID track = song.AddTrack("Audio");
		};

		Stereo MakeNoise(usize frames, f64 level = 0.5) {
			std::mt19937 random(7);
			std::uniform_real_distribution<f64> spread(-level, level);
			Stereo noise(frames);
			for (usize i = 0; i < frames; ++i) {
				noise.left[i] = (f32)spread(random);
				noise.right[i] = (f32)spread(random);
			}
			return noise;
		}

		f64 GetResidue(const std::vector<f32>& samples, usize from, usize count, f64 hertz) {
			f64 sine = 0.0;
			f64 cosine = 0.0;
			f64 power = 0.0;
			for (usize i = 0; i < count; ++i) {
				const f64 angle = dsp::kTau * hertz * (f64)i / 48000.0;
				sine += samples[from + i] * std::sin(angle);
				cosine += samples[from + i] * std::cos(angle);
				power += (f64)samples[from + i] * samples[from + i];
			}
			return std::sqrt(std::max(1.0 - 2.0 * (sine * sine + cosine * cosine) / ((f64)count * power), 0.0));
		}

		void Warp(AudioClip& audio, WarpMode mode, f64 bpm) {
			audio.warp.enabled = true;
			audio.warp.mode = mode;
			audio.warp.bpm = bpm;
		}

		void EditAudio(Tape& stage, ClipID clip, const std::function<void(AudioClip&)>& edit) {
			stage.song.Apply([&](Draft& draft) { edits::EditAudioClips(draft, {clip}, [&](AudioClip& audio, const Clip&) { edit(audio); }); });
		}
	}

	TEST(ClipPlayer, PlaysFileUnchanged) {
		Tape stage;
		const Stereo file = MakeNoise(48000);
		stage.SetSample(file);
		stage.song.AddAudio(stage.track, 1.0, 0.0, 1.0, 1.0);
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(4 * kBeat);
		EXPECT_EQ(GetPeak({out.left.begin(), out.left.begin() + kBeat}), 0.0);
		for (usize i = 0; i < 48000 - 96; ++i) {
			ASSERT_EQ(out.left[kBeat + i], file.left[i]) << i;
			ASSERT_EQ(out.right[kBeat + i], file.right[i]) << i;
		}
		EXPECT_EQ(GetPeak(out.left, 3 * kBeat), 0.0);
	}

	TEST(ClipPlayer, PlaysClipWindow) {
		Tape stage;
		const Stereo file = MakeNoise(96000);
		stage.SetSample(file);
		stage.song.AddAudio(stage.track, 0.0, 0.5, 1.0, 2.0);
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(3 * kBeat);
		for (usize i = 16; i < 48000 - 96; ++i)
			ASSERT_EQ(out.left[i], file.left[24000 + i]) << i;
		EXPECT_LT(std::abs(out.left[0]), std::abs(file.left[24000]));
		EXPECT_EQ(GetPeak(out.left, 48000), 0.0);
	}

	TEST(ClipPlayer, ReversedClipPlaysSameWindow) {
		Tape stage;
		const Stereo file = MakeNoise(96000);
		stage.SetSample(file);
		const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.5, 1.0, 2.0);
		stage.song.Apply([&](Draft& draft) { edits::ReverseClips(draft, {clip}); });
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(3 * kBeat);
		for (usize i = 16; i < 48000 - 96; ++i)
			ASSERT_EQ(out.left[i], file.left[72000 - 1 - i]) << i;
	}

	TEST(ClipPlayer, UnwarpedPitchChangesSpeed) {
		Tape stage;
		stage.SetSample(MakeSine(96000, 440.0, 0.5));
		const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 2.0, 2.0);
		EditAudio(stage, clip, [](AudioClip& audio) { audio.semitones = 12.0; });
		EXPECT_NEAR(stage.song.GetEnd(clip), 2.0, 1e-9);
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(3 * kBeat);
		EXPECT_LT(GetResidue(out.left, 4800, 38400, 880.0), 1e-4);
		EXPECT_EQ(GetPeak(out.left, 48256), 0.0);
	}

	TEST(ClipPlayer, ResamplesOtherFileRates) {
		Tape stage;
		stage.SetSample(MakeSine(88200, 1000.0, 0.5, 44100.0), "C:/test.wav", 44100);
		stage.song.AddAudio(stage.track, 0.0, 0.0, 2.0, 2.0);
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(5 * kBeat);
		EXPECT_LT(GetResidue(out.left, 4800, 86400, 1000.0), 1e-4);
		EXPECT_EQ(GetPeak(out.left, 96256), 0.0);
	}

	TEST(ClipPlayer, GainAndFades) {
		Tape stage;
		stage.SetSample(MakeSignal(96000, [](usize) { return 0.5; }));
		const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 2.0, 2.0);
		EditAudio(stage, clip, [](AudioClip& audio) {
			audio.gainDb = -6.0f;
			audio.fadeIn = 1.0;
			audio.fadeOut = 2.0;
		});
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(4 * kBeat);
		const f32 full = 0.5f * (f32)dsp::DbToGain(-6.0);
		EXPECT_NEAR(out.left[kBeat / 2], full * 0.5f, 1e-4);
		EXPECT_NEAR(out.left[kBeat + 100], full, 1e-6);
		EXPECT_NEAR(out.left[3 * kBeat], full * 0.5f, 1e-4);
	}

	TEST(ClipPlayer, SplitClipPlaysAsOne) {
		const std::vector<std::function<void(AudioClip&)>> kinds = {
			[](AudioClip&) {},
			[](AudioClip& audio) { audio.semitones = 3.0; },
			[](AudioClip& audio) { audio.reversed = true; },
			[](AudioClip& audio) { Warp(audio, WarpMode::Beats, 100.0); },
			[](AudioClip& audio) { Warp(audio, WarpMode::Tones, 100.0); },
			[](AudioClip& audio) { Warp(audio, WarpMode::Complex, 100.0); },
			[](AudioClip& audio) { Warp(audio, WarpMode::RePitch, 100.0); },
		};
		for (usize kind = 0; kind < kinds.size(); ++kind) {
			const auto play = [&](bool split) {
				Tape stage;
				stage.SetSample(MakeNoise(96000));
				const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 2.0, 2.0);
				EditAudio(stage, clip, kinds[kind]);
				if (split) {
					stage.song.Apply([&](Draft& draft) {
						const edits::ClipIDs right = edits::SplitClips(draft, {clip}, 1.1);
						edits::SplitClips(draft, right, 2.03);
					});
					EXPECT_EQ(stage.song.GetTrack(stage.track).clips.size(), 3u);
				}
				stage.Update();
				stage.Play();
				return stage.Render(4 * kBeat);
			};
			const Stereo whole = play(false);
			const Stereo halves = play(true);
			EXPECT_GT(GetPeak(whole.left), 0.1);
			for (usize i = 0; i < whole.GetFrames(); ++i)
				ASSERT_EQ(whole.left[i], halves.left[i]) << "kind " << kind << ", frame " << i;
		}
	}

	TEST(ClipPlayer, DifferentHalvesMeetWithoutClick) {
		Tape stage;
		stage.SetSample(MakeSine(96000, 100.0, 0.5));
		const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 2.0, 2.0);
		stage.song.Apply([&](Draft& draft) {
			const edits::ClipIDs right = edits::SplitClips(draft, {clip}, 1.0 + 0.25 / 100.0 * 2.0);
			edits::EditAudioClips(draft, right, [](AudioClip& audio, const Clip&) { audio.gainDb = -20.0f; });
		});
		stage.Update();
		stage.Play();
		EXPECT_LT(GetSteepest(stage.Render(3 * kBeat).left), 0.05);
	}

	TEST(ClipPlayer, WarpedClipFollowsTempo) {
		Tape stage;
		stage.SetSample(MakeSine(192000, 440.0, 0.5));
		const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 4.0, 4.0);
		EditAudio(stage, clip, [](AudioClip& audio) { Warp(audio, WarpMode::Tones, 120.0); });
		EXPECT_NEAR(stage.song.GetEnd(clip), 8.0, 1e-9);
		stage.song.Apply([](Draft& draft) { draft.EditProject().bpm = 100.0; });
		EXPECT_NEAR(stage.song.GetEnd(clip), 8.0, 1e-9);
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(240000);
		EXPECT_LT(GetResidue(out.left, 4800, 200000, 440.0), 0.01);
		EXPECT_GT(GetPeak({out.left.begin() + 229000, out.left.begin() + 230000}), 0.4);
		EXPECT_EQ(GetPeak(out.left, 230656), 0.0);
	}

	TEST(ClipPlayer, UnwarpedClipIgnoresTempoCurve) {
		Tape stage;
		const Stereo file = MakeNoise(96000);
		stage.SetSample(file);
		const ParamRef tempo = {stage.song.project->master->id, (ParamKey)MixerParam::BPM, "BPM"};
		stage.song.Apply([&](Draft& draft) {
			edits::AddPoint(draft, tempo, 0.0, 90.0);
			edits::AddPoint(draft, tempo, 4.0, 160.0);
		});
		stage.song.AddAudio(stage.track, 0.0, 0.0, 2.0, 2.0);
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(4 * kBeat);
		for (usize i = 0; i < 96000 - 200; ++i)
			ASSERT_EQ(out.left[i], file.left[i]) << i;
	}

	TEST(ClipPlayer, JumpsLoopsAndStopsDontClick) {
		for (const bool warped : {false, true}) {
			Tape stage;
			stage.SetSample(MakeSine(480000, 100.0, 0.5));
			const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 10.0);
			if (warped)
				EditAudio(stage, clip, [](AudioClip& audio) { Warp(audio, WarpMode::Tones, 110.0); });
			stage.options.looping = true;
			stage.options.loopStart = 4.0;
			stage.options.loopEnd = 4.507;
			stage.Update();
			stage.Play();
			std::vector<f32> all;
			const auto render = [&](usize frames) {
				const Stereo out = stage.Render(frames);
				all.insert(all.end(), out.left.begin(), out.left.end());
			};
			render(5 * 256);
			stage.Seek(1.003);
			render(5 * 256);
			stage.Seek(4.1);
			render(2 * kBeat);
			stage.Stop();
			render(5 * 256);
			EXPECT_EQ(all.back(), 0.0f);
			stage.Play(2.0012);
			render(5 * 256);
			EXPECT_LT(GetSteepest(all, 32), 0.04) << (warped ? "warped" : "plain");
		}
	}

	TEST(ClipPlayer, EditsUnderPlayheadDontClick) {
		Tape stage;
		stage.SetSample(MakeSine(480000, 100.0, 0.5));
		const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 10.0);
		stage.Update();
		stage.Play();
		std::vector<f32> all;
		const auto render = [&] {
			stage.Update();
			const Stereo out = stage.Render(7 * 256);
			all.insert(all.end(), out.left.begin(), out.left.end());
		};
		render();
		EditAudio(stage, clip, [](AudioClip& audio) { audio.gainDb = -20.0f; });
		render();
		EditAudio(stage, clip, [](AudioClip& audio) { audio.semitones = 5.0; });
		render();
		stage.song.Apply([&](Draft& draft) { edits::MoveClips(draft, {{clip, stage.track, 0.013}}); });
		render();
		stage.song.Apply([&](Draft& draft) { edits::SetClipsEnabled(draft, {clip}, false); });
		render();
		EXPECT_EQ(all.back(), 0.0f);
		stage.song.Apply([&](Draft& draft) { edits::SetClipsEnabled(draft, {clip}, true); });
		render();
		stage.song.Apply([&](Draft& draft) { edits::DeleteClips(draft, {clip}); });
		render();
		EXPECT_EQ(all.back(), 0.0f);
		EXPECT_LT(GetSteepest(all), 0.02);
	}

	TEST(ClipPlayer, MovedFadeDoesntClick) {
		Tape stage;
		stage.SetSample(MakeSignal(480000, [](usize) { return 0.5; }));
		const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 10.0);
		std::vector<f32> all;
		stage.Play();
		for (const f64 fade : {0.0, 19.0, 4.0, 0.0}) {
			EditAudio(stage, clip, [&](AudioClip& audio) { audio.fadeOut = fade; });
			stage.Update();
			const Stereo out = stage.Render(4 * kBeat);
			all.insert(all.end(), out.left.begin(), out.left.end());
		}
		EXPECT_LT(GetSteepest(all), 0.01);
	}

	TEST(ClipPlayer, EditsAtJumpsDontClick) {
		const std::function<void(Tape&)> jumps[] = {
			[](Tape&) {},
			[](Tape& stage) { stage.Seek(1.003); },
			[](Tape& stage) { stage.Stop(); },
		};
		for (usize kind = 0; kind < std::size(jumps); ++kind) {
			Tape stage;
			stage.SetSample(MakeSine(480000, 100.0, 0.5));
			const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 10.0);
			stage.options.looping = true;
			stage.options.loopStart = 1.001;
			stage.options.loopEnd = 200.0 * 256.0 / kBeat;
			stage.Update();
			stage.Play();
			std::vector<f32> all = stage.Render(200 * 256).left;
			jumps[kind](stage);
			EditAudio(stage, clip, [](AudioClip& audio) { audio.gainDb = -20.0f; });
			stage.Update();
			const Stereo out = stage.Render(4 * 256);
			all.insert(all.end(), out.left.begin(), out.left.end());
			EXPECT_LT(GetSteepest(all), 0.04) << "kind " << kind;
		}
	}

	TEST(ClipPlayer, RisesDontWaitForOldPlace) {
		Tape stage;
		stage.SetSample(MakeSignal(480000, [](usize) { return 0.5; }));
		stage.song.AddAudio(stage.track, 0.0, 0.0, 1.0);
		stage.song.AddAudio(stage.track, 10.0, 0.0, 3.0);
		const auto mute = [&](bool on) {
			stage.song.Apply([&](Draft& draft) { edits::SetMute(draft, {stage.track}, on); });
			stage.Update();
			stage.Render(1024);
		};
		stage.Update();
		stage.Play();
		stage.Render(256);
		stage.Seek(11.0);
		stage.Render(256);
		mute(true);
		stage.Seek(1.0);
		stage.Render(256);
		mute(false);
		EXPECT_EQ(stage.Render(256).left.back(), 0.5f);
		stage.Seek(9.5);
		stage.Render(256);
		stage.song.Apply([](Draft& draft) { draft.EditProject().bpm = 240.0; });
		stage.Update();
		EXPECT_EQ(stage.Render(kBeat / 2).left.back(), 0.5f);
	}

	TEST(ClipPlayer, WarpedHalfOutlivesOtherHalf) {
		for (const WarpMode mode : {WarpMode::Beats, WarpMode::Tones, WarpMode::Complex}) {
			Tape stage;
			stage.SetSample(MakeSine(480000, 100.0, 0.5));
			const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 10.0);
			EditAudio(stage, clip, [&](AudioClip& audio) { Warp(audio, mode, 100.0); });
			stage.song.Apply([&](Draft& draft) { edits::SplitClips(draft, {clip}, 2.0); });
			stage.Update();
			stage.Play();
			std::vector<f32> all = stage.Render(3 * kBeat).left;
			stage.song.Apply([&](Draft& draft) { edits::DeleteClips(draft, {clip}); });
			stage.Update();
			const Stereo out = stage.Render(kBeat);
			all.insert(all.end(), out.left.begin(), out.left.end());
			EXPECT_LT(GetSteepest(all, kBeat), 0.02) << (int)mode;
		}
	}

	TEST(ClipPlayer, FluctuationChangesWhilePlaying) {
		const auto play = [](f32 fluctuation) {
			Tape stage;
			stage.SetSample(MakeNoise(480000));
			const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 10.0);
			EditAudio(stage, clip, [](AudioClip& audio) {
				Warp(audio, WarpMode::Texture, 100.0);
				audio.warp.fluctuation = 0.0f;
			});
			stage.Update();
			stage.Play();
			stage.Render(kBeat);
			EditAudio(stage, clip, [&](AudioClip& audio) { audio.warp.fluctuation = fluctuation; });
			stage.Update();
			stage.Render(kBeat);
			return stage.Render(kBeat);
		};
		EXPECT_NE(play(0.0f).left, play(1.0f).left);
	}

	TEST(ClipPlayer, FormantsIgnoreSampleRate) {
		const auto getLevels = [](f64 rate) {
			Tape stage;
			stage.compiler.SetSampleRate(rate);
			stage.SetSample(MakeSignal(192000, [](usize i) {
				f64 sum = 0.0;
				for (u32 harmonic = 1; harmonic <= 40; ++harmonic) {
					const f64 hertz = 150.0 * harmonic;
					sum += 0.1 * std::exp(-std::pow((hertz - 1200.0) / 400.0, 2.0)) * std::sin(dsp::kTau * hertz * (f64)i / 48000.0 + harmonic);
				}
				return sum;
			}));
			const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 4.0, 4.0);
			EditAudio(stage, clip, [](AudioClip& audio) {
				Warp(audio, WarpMode::ComplexPro, 120.0);
				audio.semitones = 12.0;
				audio.warp.formants = 1.0f;
				audio.warp.grainMs = 80.0f;
			});
			stage.Update();
			stage.Play();
			const Stereo out = stage.Render((usize)(2.0 * rate));
			std::vector<f64> levels;
			for (const f64 hertz : {600.0, 1200.0, 1800.0, 2400.0}) {
				f64 real = 0.0;
				f64 imaginary = 0.0;
				for (usize i = (usize)rate; i < (usize)(2.0 * rate); ++i) {
					real += out.left[i] * std::cos(dsp::kTau * hertz * (f64)i / rate);
					imaginary += out.left[i] * std::sin(dsp::kTau * hertz * (f64)i / rate);
				}
				levels.push_back(dsp::GainToDb(std::hypot(real, imaginary) / rate));
			}
			return levels;
		};
		const std::vector<f64> usual = getLevels(48000.0);
		const std::vector<f64> twice = getLevels(96000.0);
		for (usize i = 0; i < usual.size(); ++i)
			EXPECT_NEAR(twice[i], usual[i], 1.5) << i;
	}

	TEST(ClipPlayer, EditsElsewhereDontChangeSamples) {
		const auto play = [](bool edit) {
			Tape stage;
			stage.SetSample(MakeNoise(480000));
			const ClipID clip = stage.song.AddAudio(stage.track, 0.0, 0.0, 10.0);
			EditAudio(stage, clip, [](AudioClip& audio) { Warp(audio, WarpMode::Beats, 110.0); });
			stage.Update();
			stage.Play();
			Stereo out(0);
			for (u32 i = 0; i < 20; ++i) {
				if (edit) {
					const TrackID other = stage.song.AddTrack();
					stage.song.AddMIDI(other, i, 1.0, {MakeNote(0.0)});
					stage.song.AddDevice(other, "EQEight");
					stage.Update();
				}
				const Stereo part = stage.Render(1024);
				out.left.insert(out.left.end(), part.left.begin(), part.left.end());
			}
			return out;
		};
		EXPECT_EQ(play(false).left, play(true).left);
	}

	TEST(ClipPlayer, ClipIsSilentUntilFileLoads) {
		Tape stage;
		stage.song.AddAudio(stage.track, 0.0, 0.0, 1.0, 1.0);
		stage.Update();
		stage.Play();
		EXPECT_EQ(GetPeak(stage.Render(512).left), 0.0);
		const Stereo file = MakeNoise(48000);
		stage.SetSample(file);
		stage.Update();
		const Stereo out = stage.Render(512);
		for (usize i = 64; i < 512; ++i)
			ASSERT_EQ(out.left[i], file.left[512 + i]) << i;
	}

	TEST(ClipPlayer, LaterClipCutsEarlierOne) {
		Tape stage;
		stage.SetSample(MakeSignal(96000, [](usize) { return 0.25; }));
		stage.song.AddAudio(stage.track, 0.0, 0.0, 2.0, 2.0);
		stage.song.AddAudio(stage.track, 4.0, 0.0, 0.5, 2.0);
		stage.song.Apply([](Draft& draft) { draft.EditProject().bpm = 240.0; });
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(96000);
		EXPECT_LE(GetPeak(out.left), 0.26);
		EXPECT_EQ(out.left[47000], 0.25f);
		EXPECT_EQ(out.left[49000], 0.25f);
		EXPECT_EQ(GetPeak(out.left, 72256), 0.0);
	}
}
