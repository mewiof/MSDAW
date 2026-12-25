#include "Stage.h"

#include <random>

namespace daw::test {
	namespace {
		struct Lane : Stage {
			TrackID track = song.AddTrack("Lead");
			DeviceID synth = AddPlugin(track, "Tone");

			TestPlugin& GetSynth() { return Get(synth); }
		};
	}

	TEST(Sequencer, NotesAreFrameAccurate) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 1.0, 2.0, {MakeNote(0.0, 0.5, 60), MakeNote(0.75, 0.25, 64)});
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(4 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 24000, 60 off 36000, 64 on 42000, 64 off 48000");
		EXPECT_EQ(out.left[23999], 0.0f);
		EXPECT_EQ(out.left[24000], 0.1f);
		EXPECT_EQ(out.left[35999], 0.1f);
		EXPECT_EQ(out.left[36000], 0.0f);
	}

	TEST(Sequencer, ClipOnlyPlaysWindow) {
		Lane stage;
		const ClipID clip = stage.song.AddMIDI(stage.track, 0.0, 4.0, {MakeNote(0.0, 1.5, 60), MakeNote(1.0, 0.5, 62), MakeNote(2.5, 1.0, 64), MakeNote(3.0, 1.0, 65)});
		stage.song.Apply([&](Draft& draft) {
			edits::ResizeClipLeft(draft, clip, 1.0, 0.25);
			edits::ResizeClipRight(draft, clip, 3.0, 0.25);
		});
		stage.Update();
		stage.Play();
		stage.Render(5 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "62 on 24000, 62 off 36000, 64 on 60000, 64 off 72000");
	}

	TEST(Sequencer, RepeatedKeyReleasesBeforeRetrigger) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 4.0, {MakeNote(0.0, 1.0, 60), MakeNote(1.0, 1.0, 60)});
		stage.song.AddMIDI(stage.track, 4.0, 1.0, {MakeNote(0.0, 1.0, 60)});
		stage.Update();
		stage.Play();
		stage.Render(6 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 60 off 24000, 60 on 24000, 60 off 48000, 60 on 96000, 60 off 120000");
	}

	TEST(Sequencer, OverlappingKeyEndsPreviousNote) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 4.0, {MakeNote(0.0, 2.0, 60), MakeNote(1.0, 0.5, 60)});
		stage.Update();
		stage.Play();
		stage.Render(3 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 60 off 24000, 60 on 24000, 60 off 36000");
	}

	TEST(Sequencer, StartOnNotePlaysIt) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(1.0, 1.0, 60), MakeNote(3.0, 1.0, 62)});
		stage.Update();
		stage.Play(3.0);
		stage.Render(2 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "62 on 72000, 62 off 96000");
	}

	TEST(Sequencer, StartInsideNotePlaysRest) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(0.0, 4.0, 60)});
		stage.Update();
		stage.Play(2.0);
		stage.Render(3 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 48000, 60 off 96000");

		Lane without;
		without.options.chaseNotes = false;
		without.song.AddMIDI(without.track, 0.0, 8.0, {MakeNote(0.0, 4.0, 60)});
		without.Update();
		without.Play(2.0);
		without.Render(3 * kBeat);
		EXPECT_EQ(without.GetSynth().Describe(), "");
	}

	TEST(Sequencer, StopAndSeekReleaseNotes) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(0.0, 4.0, 60)});
		stage.Update();
		stage.Play();
		stage.Render(2560);
		stage.Stop();
		stage.Render(2560);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 60 off 2560");
		EXPECT_EQ(stage.GetSynth().resets, 1u);
		stage.Play(1.0);
		stage.Render(2560);
		stage.Seek(5.0);
		stage.Render(2560);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 60 off 2560, 60 on 24000, 60 off 120000");
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 0u);
	}

	TEST(Sequencer, SecondStopSilencesAll) {
		Lane stage;
		stage.Update();
		stage.Play();
		stage.Render(256);
		stage.Stop();
		stage.Render(256);
		EXPECT_EQ(stage.GetSynth().resets, 1u);
		stage.SendLive(stage.track, MIDIEvent::NoteOn(0, 60, 100, -1));
		stage.Stop();
		stage.Render(256);
		EXPECT_EQ(stage.GetSynth().resets, 2u);
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 0u);
	}

	TEST(Sequencer, LoopIsFrameAccurate) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(0.0, 0.5, 60), MakeNote(1.5, 4.0, 62)});
		stage.options.looping = true;
		stage.options.loopEnd = 2.0;
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(6 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 60 off 12000, 62 on 36000, 62 off 0, 60 on 0, 60 off 12000, 62 on 36000, 62 off 0, 60 on 0, 60 off 12000, 62 on 36000, 62 off 0, 60 on 0");
		for (usize i = 0; i < 2 * kBeat; ++i) {
			ASSERT_EQ(out.left[i], out.left[i + 2 * kBeat]) << i;
			ASSERT_EQ(out.left[i], out.left[i + 4 * kBeat]) << i;
		}
	}

	TEST(Sequencer, PlaybackContinuesAfterLoop) {
		Lane stage;
		stage.options.looping = true;
		stage.options.loopEnd = 2.0;
		stage.Update();
		stage.Play(3.0);
		stage.Render(2 * kBeat);
		EXPECT_GE(stage.GetSynth().positions.back().beat, 4.9);
	}

	TEST(Sequencer, DeletedClipReleasesNotes) {
		Lane stage;
		const ClipID clip = stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(0.0, 4.0, 60), MakeNote(0.0, 4.0, 64)});
		stage.Update();
		stage.Play();
		stage.Render(2560);
		stage.song.Apply([&](Draft& draft) { edits::DeleteClips(draft, {clip}); });
		stage.Update();
		stage.Render(2560);
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 0u);
		EXPECT_EQ(stage.GetSynth().events.size(), 4u);
	}

	TEST(Sequencer, EditedNoteUsesNewEnd) {
		Lane stage;
		const ClipID clip = stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(0.0, 1.0, 60), MakeNote(0.0, 1.0, 64)});
		const SequenceID sequence = stage.song.GetClip(clip).GetMIDI()->sequence;
		stage.Update();
		stage.Play();
		stage.Render(2560);
		stage.song.Apply([&](Draft& draft) {
			for (Note& note : draft.EditSequence(sequence)->notes) {
				if (note.pitch == 60)
					note.duration = 2.0;
				else
					note.duration = 0.25;
			}
		});
		stage.Update();
		stage.Render(3 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 64 on 0, 64 off 6000, 60 off 48000");
	}

	TEST(Sequencer, SplitsKeepHeldNotes) {
		using Edit = std::function<void(Draft&, TrackID, ClipID)>;
		const Edit kinds[] = {
			[](Draft& draft, TrackID, ClipID clip) { edits::SplitClips(draft, {clip}, 2.0); },
			[](Draft& draft, TrackID, ClipID clip) { edits::MakeClipsUnique(draft, {clip}); },
			[](Draft& draft, TrackID track, ClipID) { edits::AddMIDIClip(draft, track, 1.0, 1.0, "Dropped"); },
		};
		for (usize kind = 0; kind < std::size(kinds); ++kind) {
			Lane stage;
			const ClipID clip = stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(2.5, 3.5, 60)});
			stage.song.Apply([&](Draft& draft) { edits::DuplicateClips(draft, {clip}); });
			stage.Update();
			stage.Play();
			stage.Render(3 * kBeat);
			stage.song.Apply([&](Draft& draft) { kinds[kind](draft, stage.track, clip); });
			stage.Update();
			stage.Render(4 * kBeat);
			EXPECT_EQ(stage.GetSynth().Describe(), "60 on 60000, 60 off 144000") << "kind " << kind;
		}
	}

	TEST(Sequencer, EditsElsewhereKeepNotes) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(0.0, 1.0, 60)});
		stage.Update();
		stage.Play();
		stage.Render(2560);
		stage.song.AddMIDI(stage.track, 16.0, 4.0, {MakeNote(0.0)});
		stage.song.AddTrack("Other");
		stage.Update();
		stage.Render(2 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 60 off 24000");
	}

	TEST(Sequencer, TempoChangeKeepsBeatAndNotes) {
		Lane stage;
		stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(0.0, 2.0, 60), MakeNote(3.0, 1.0, 62)});
		stage.Update();
		stage.Play();
		stage.Render(25600);
		stage.song.Apply([](Draft& draft) { draft.EditProject().bpm = 60.0; });
		stage.Update();
		stage.Render(256);
		EXPECT_NEAR(stage.GetSynth().positions.back().beat, 25600.0 / kBeat, 1e-4);
		stage.Render(5 * 2 * kBeat);
		EXPECT_EQ(stage.GetSynth().Describe(), "60 on 0, 60 off 96000, 62 on 144000, 62 off 192000");
	}

	TEST(Sequencer, TempoChangeKeepsPastPositions) {
		Lane stage;
		stage.AddPlugin(stage.track, "Gain", 4800);
		const DeviceID late = stage.AddPlugin(stage.track, "Gain");
		stage.Update();
		stage.Play();
		stage.Render(20 * kBeat);
		for (const f64 bpm : {125.0, 60.0, 180.0}) {
			stage.song.Apply([&](Draft& draft) { draft.EditProject().bpm = bpm; });
			stage.Update();
			stage.Render(9600);
		}
		f64 before = 0.0;
		for (const PlayState& play : stage.Get(late).positions) {
			if (!play.playing)
				continue;
			EXPECT_NEAR(play.beat, before, 0.05);
			before = play.beat;
		}
		EXPECT_GT(before, 20.5);
	}

	TEST(Sequencer, NotesFollowTempoCurve) {
		Lane stage;
		const ParamRef tempo = {stage.song.project->master->id, (ParamKey)MixerParam::BPM, "BPM"};
		stage.song.Apply([&](Draft& draft) {
			edits::AddPoint(draft, tempo, 0.0, 120.0);
			edits::AddPoint(draft, tempo, 4.0, 60.0);
		});
		stage.song.AddMIDI(stage.track, 0.0, 8.0, {MakeNote(4.0, 1.0, 60)});
		stage.Update();
		stage.Play();
		stage.Render(8 * kBeat);
		const TempoMap map = stage.song.GetTempo();
		EXPECT_EQ(stage.GetSynth().Describe(), std::format("60 on {}, 60 off {}", map.GetFrame(4.0, 48000.0), map.GetFrame(5.0, 48000.0)));
		EXPECT_GT(map.GetFrame(4.0, 48000.0), 4 * (i64)kBeat);
	}

	TEST(Sequencer, LiveNotesReachTrack) {
		Lane stage;
		const TrackID other = stage.song.AddTrack("Other");
		const DeviceID second = stage.AddPlugin(other, "Tone");
		stage.Update();
		stage.Render(256);
		stage.SendLive(stage.track, MIDIEvent::NoteOn(10, 60, 100, -1));
		stage.Render(256);
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 1u);
		EXPECT_EQ(stage.Get(second).events.size(), 0u);
		stage.Play();
		stage.Render(256);
		stage.Stop();
		stage.Render(256);
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 1u);
		stage.SendLive(stage.track, MIDIEvent::NoteOff(0, 60, -1));
		stage.Render(256);
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 0u);
	}

	TEST(Sequencer, ShortKeyTapEnds) {
		Lane stage;
		stage.Update();
		stage.SendLive(stage.track, MIDIEvent::NoteOn(0, 60, 100, -1));
		stage.SendLive(stage.track, MIDIEvent::NoteOff(0, 60, -1));
		stage.SendLive(stage.track, MIDIEvent::NoteOn(255, 62, 100, -1));
		stage.SendLive(stage.track, MIDIEvent::NoteOff(255, 62, -1));
		stage.Render(512);
		EXPECT_EQ(stage.GetSynth().events.size(), 4u);
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 0u);
	}

	TEST(Sequencer, ShortLoopEndsNotes) {
		Lane stage;
		std::vector<Note> notes;
		for (u32 i = 0; i < 4000; ++i)
			notes.push_back(MakeNote(i / 100000.0, 0.01, (u8)(i % 128)));
		stage.song.AddMIDI(stage.track, 0.0, 4.0, notes);
		stage.options.looping = true;
		stage.options.loopEnd = 0.25;
		stage.Update();
		stage.Play();
		stage.Render(4 * kBeat);
		stage.Stop();
		stage.Render(256);
		EXPECT_EQ(stage.GetSynth().GetHeldCount(), 0u);
	}

	TEST(Sequencer, RandomEditsEndNotes) {
		for (u32 seed = 0; seed < 20; ++seed) {
			std::mt19937 random(seed);
			const auto roll = [&](u32 sides) { return random() % sides; };
			Lane stage;
			const TrackID other = stage.song.AddTrack("Other");
			const DeviceID second = stage.AddPlugin(other, "Tone");
			stage.options.looping = roll(2);
			stage.options.loopStart = 1.0;
			stage.options.loopEnd = 1.0 + 0.1 * (1 + roll(30));
			std::vector<ClipID> clips;
			for (u32 step = 0; step < 120; ++step) {
				switch (roll(9)) {
				case 0:
				case 1: {
					std::vector<Note> notes;
					for (u32 i = 0; i < 12; ++i)
						notes.push_back(MakeNote(roll(40) * 0.1, 0.05 + roll(20) * 0.1, (u8)(60 + roll(6))));
					clips.push_back(stage.song.AddMIDI(roll(2) ? stage.track : other, roll(8), 1.0 + roll(4), notes));
					break;
				}
				case 2:
					if (!clips.empty())
						stage.song.Apply([&](Draft& draft) { edits::DeleteClips(draft, {clips[roll((u32)clips.size())]}); });
					break;
				case 3:
					if (!clips.empty())
						stage.song.Apply([&](Draft& draft) { edits::MoveClips(draft, {{clips[roll((u32)clips.size())], roll(2) ? stage.track : other, (f64)roll(8)}}); });
					break;
				case 4:
					stage.song.Apply([&](Draft& draft) { draft.EditProject().bpm = 60.0 + roll(120); });
					break;
				case 5:
					stage.song.Apply([&](Draft& draft) { edits::SetMute(draft, {roll(2) ? stage.track : other}, roll(2)); });
					break;
				case 6:
					stage.Seek(roll(80) * 0.1);
					break;
				case 7:
					stage.Play(roll(80) * 0.1);
					break;
				default:
					stage.Stop();
					break;
				}
				stage.Update();
				stage.Render(256 * (1 + roll(20)));
			}
			stage.Stop();
			stage.song.Apply([&](Draft& draft) { edits::SetMute(draft, {stage.track, other}, false); });
			stage.Update();
			stage.Render(512);
			for (const DeviceID id : {stage.synth, second}) {
				EXPECT_EQ(stage.Get(id).strayEnds, 0u) << "seed " << seed;
				EXPECT_EQ(stage.Get(id).GetHeldCount(), 0u) << "seed " << seed;
			}
		}
	}

	TEST(Sequencer, NotesEndAfterLatencyChange) {
		for (u32 seed = 0; seed < 20; ++seed) {
			std::mt19937 random(seed);
			const auto roll = [&](u32 sides) { return random() % sides; };
			Lane stage;
			const TrackID other = stage.song.AddTrack("Other");
			std::vector<TrackID> tracks = {stage.track, other};
			std::vector<DeviceID> devices = {stage.synth};
			for (u32 i = 0; i < 4; ++i)
				devices.push_back(stage.AddPlugin(tracks[i % 2], "Tone", roll(3000)));
			for (const TrackID track : tracks) {
				std::vector<Note> notes;
				for (u32 i = 0; i < 100; ++i)
					notes.push_back(MakeNote(roll(160) * 0.05, 0.02 + roll(20) * 0.05, (u8)(60 + roll(12))));
				stage.song.AddMIDI(track, 0.0, 8.0, notes);
			}
			stage.options.looping = true;
			stage.options.loopEnd = 8.0;
			stage.Update();
			stage.Play();
			for (u32 step = 0; step < 150; ++step) {
				const DeviceID device = devices[roll((u32)devices.size())];
				switch (roll(6)) {
				case 0:
				case 1:
					stage.Get(device).latency = roll(3) ? roll(5000) : 0;
					break;
				case 2:
					stage.song.Apply([&](Draft& draft) { edits::MoveDevices(draft, {device}, tracks[roll(2)], roll(4)); });
					break;
				case 3:
					stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {device}, roll(2)); });
					break;
				case 4:
					stage.SendLive(tracks[roll(2)], MIDIEvent::NoteOn(roll(256), (u8)(60 + roll(12)), 100, -1));
					break;
				default:
					stage.SendLive(tracks[roll(2)], MIDIEvent::NoteOff(roll(256), (u8)(60 + roll(12)), -1));
					break;
				}
				stage.Update();
				stage.Render(256 * (1 + roll(30)));
			}
			RenderCommand command;
			command.kind = RenderCommand::Kind::ReleaseLive;
			ASSERT_TRUE(stage.renderer.Send(command));
			stage.Stop();
			stage.Render(30000);
			for (const DeviceID id : devices)
				EXPECT_TRUE(stage.Get(id).GetHeldCount() == 0 || !stage.song.GetDevice(id).enabled) << "seed " << seed;
		}
	}

	TEST(Timeline, ReturnsPastWindows) {
		Timeline timeline;
		timeline.Add({1000, 0, false, false});
		timeline.Add({2000, 500, true, true});
		timeline.Add({2100, 0, true, true});
		std::string text;
		timeline.ForEach(1950, 256, [&](const TimelineEntry& entry, u32 from, u32 to) {
			text += std::format("{}-{}@{} ", from, to, entry.GetFrame(1950 + from));
		});
		EXPECT_EQ(text, "0-50@0 50-150@500 150-256@0 ");
		EXPECT_EQ(timeline.At(2099).GetFrame(2099), 599);
		EXPECT_EQ(timeline.At(10).GetFrame(10), 0);
		for (u32 i = 0; i < 500; ++i)
			timeline.Add({3000 + (u64)i * 10, i, true, true});
		EXPECT_EQ(timeline.At(7990).GetFrame(7990), 499);
	}
}
