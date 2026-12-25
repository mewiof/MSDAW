#include "SessionRig.h"

#include "Base/File.h"
#include "Base/Process.h"
#include "Media/Decoder.h"

#include <array>
#include <cstring>

namespace daw::test {
	namespace {
		class Shell {
		public:
			Shell() : folder(std::filesystem::temp_directory_path() / std::format("MSDAWConsole{}", GetProcessNumber())) { std::filesystem::create_directories(folder); }
			~Shell() {
				std::error_code error;
				std::filesystem::remove_all(folder, error);
			}

			std::string Run(const std::vector<std::string>& arguments, const std::string& input = {}) {
				return RunProgram(MSDAW_TEST_CONSOLE, arguments, input, code);
			}
			std::string GetPath(const std::string& name) const { return PathText(folder / TextPath(name)); }

			std::filesystem::path folder;
			u32 code = 0;
		};

		std::string GetPlugin(const std::string& file) { return PathText(kPlugins / file); }

		std::vector<f32> ReadFloats(const std::string& path) {
			std::string bytes;
			EXPECT_TRUE(ReadFile(TextPath(path), bytes));
			std::vector<f32> values(bytes.size() / sizeof(f32));
			std::memcpy(values.data(), bytes.data(), values.size() * sizeof(f32));
			return values;
		}
	}

	TEST(Console, PrintsUsage) {
		Shell shell;
		EXPECT_NE(shell.Run({"--help"}).find("--render"), std::string::npos);
		EXPECT_EQ(shell.code, 0u);
		EXPECT_NE(shell.Run({"--nothing"}).find("--render"), std::string::npos);
		EXPECT_EQ(shell.code, 2u);
		EXPECT_EQ(shell.Run({"--params"}), "usage: --params <plugin> [classId|-] [state.bin]\n");
		EXPECT_EQ(shell.code, 2u);
	}

	TEST(Console, InspectsPlugins) {
		Shell shell;
		EXPECT_EQ(shell.Run({"--params", GetPlugin(VST2("TestVST2"))}), "# Test Effect instrument=0 params=4\n0\tGain\t1.000000\t100.0 %\n1\tTone\t0.500000\t50.0\n2\tSide\t0.000000\t0.0\n3\tSpare\t0.250000\t25.0\n");
		EXPECT_EQ(shell.code, 0u);
		EXPECT_EQ(shell.Run({"--params", GetPlugin("Bundle.vst3"), kSynthID}).substr(0, 13), "# Test Synth ");
		EXPECT_EQ(shell.Run({"--sweep", GetPlugin("TestVST3.vst3"), "-", "0", "2"}), "0.000000\t0.0 %\n0.500000\t50.0 %\n1.000000\t100.0 %\n");
		EXPECT_EQ(shell.Run({"--classes", GetPlugin("TestVST3.vst3")}), "11111111222222223333333344444441\tTest Effect\tsynth=0\n11111111222222223333333344444442\tTest Synth\tsynth=1\n");
		EXPECT_EQ(shell.Run({"--params", GetPlugin(VST2("Missing"))}), "could not open " + GetPlugin(VST2("Missing")) + "\n");
		EXPECT_EQ(shell.code, 1u);
		shell.Run({"--params", GetPlugin(VST2("Crash"))});
		EXPECT_NE(shell.code, 0u);
	}

	TEST(Console, WritesAndChangesStates) {
		Shell shell;
		const std::string plugin = GetPlugin(VST2("TestVST2"));
		EXPECT_EQ(shell.Run({"--state", plugin, "-", shell.GetPath("first.bin")}), "wrote 16 bytes\n");
		EXPECT_EQ(ReadFloats(shell.GetPath("first.bin")), (std::vector<f32>{1.0f, 0.5f, 0.0f, 0.25f}));
		ASSERT_TRUE(WriteFileAtomic(shell.folder / "params.txt", "1 0.75\n3 1.5\n99 0.5\n"));
		EXPECT_EQ(shell.Run({"--bake", plugin, "-", shell.GetPath("first.bin"), shell.GetPath("params.txt"), shell.GetPath("second.bin")}), "set 2 parameters, wrote 16 bytes\n");
		EXPECT_EQ(ReadFloats(shell.GetPath("second.bin")), (std::vector<f32>{1.0f, 0.75f, 0.0f, 1.0f}));
		EXPECT_EQ(shell.Run({"--params", plugin, "-", shell.GetPath("second.bin")}).substr(36, 26), "0\tGain\t1.000000\t100.0 %\n1\t");
	}

	TEST(Console, RendersNote) {
		Shell shell;
		for (const char* stateFirst : {"0", "1"}) {
			const std::string output = shell.Run({"--probe", GetPlugin(VST2("Synth")), "-", "-", shell.GetPath("note.wav"), stateFirst, "60"});
			EXPECT_EQ(shell.code, 0u);
			Sample sample;
			ASSERT_TRUE(LoadSample(shell.folder / "note.wav", sample));
			EXPECT_EQ(sample.left.size(), 187u * 512u);
			EXPECT_EQ(sample.left[4 * 512 - 1], 0.0f);
			EXPECT_NEAR(sample.left[4 * 512], 0.05f, 0.0001f);
			EXPECT_NEAR(sample.left[93 * 512 - 1], 0.05f, 0.0001f);
			EXPECT_EQ(sample.left[93 * 512], 0.0f);
			EXPECT_EQ(output, "rms 0.03449\n");
		}
	}

	TEST(Console, RendersProject) {
		SessionRig rig;
		const TrackID track = rig.AddTrack("Synth");
		rig.AddPlugin(track, VST2("Synth"));
		rig.AddPlugin(track, VST2("Missing"));
		rig.Apply([&](Draft& draft) { edits::AddMIDIClip(draft, track, 0.0, 2.0, "Clip", {MakeNote(0.0, 2.0)}); });
		rig.AddTrack("Other");
		ASSERT_TRUE(rig.session.Save(rig.folder / TextPath("Lärm.msdaw")));

		Shell shell;
		const std::string project = PathText(rig.folder / TextPath("Lärm.msdaw"));
		EXPECT_EQ(shell.Run({"--render", project, shell.GetPath("all.wav")}), "loaded 2 tracks\nrendered " + shell.GetPath("all.wav") + "\n");
		EXPECT_EQ(shell.code, 0u);
		Sample sample;
		ASSERT_TRUE(LoadSample(shell.folder / "all.wav", sample));
		EXPECT_EQ(sample.left.size(), 6u * 24000u);
		EXPECT_NEAR(sample.left[1000], 0.05f, 0.0001f);
		EXPECT_EQ(sample.left[60000], 0.0f);
		shell.Run({"--render", project, shell.GetPath("part.wav"), "1", "1.5"});
		ASSERT_TRUE(LoadSample(shell.folder / "part.wav", sample));
		EXPECT_EQ(sample.left.size(), 12000u);
		using Words = std::vector<std::string>;
		for (const Words& range : {Words{"4"}, Words{"4", "2"}, Words{"-4", "4"}, Words{"one", "two"}, Words{"1", "2x"}, Words{"nan", "4"}}) {
			Words words = {"--render", project, shell.GetPath("wrong.wav")};
			words.insert(words.end(), range.begin(), range.end());
			EXPECT_EQ(shell.Run(words), "usage: --render <project> <out.wav> [startBeat endBeat]\n") << range[0];
			EXPECT_EQ(shell.code, 2u) << range[0];
		}
		EXPECT_FALSE(std::filesystem::exists(shell.folder / "wrong.wav"));
		shell.Run({"--render", project, shell.GetPath("whole.wav"), "0", "0"});
		ASSERT_TRUE(LoadSample(shell.folder / "whole.wav", sample));
		EXPECT_EQ(sample.left.size(), 6u * 24000u);

		EXPECT_EQ(shell.Run({"--render", shell.GetPath("none.msdaw"), shell.GetPath("none.wav")}), "could not open " + shell.GetPath("none.msdaw") + "\n");
		EXPECT_EQ(shell.code, 1u);
	}

	TEST(Console, ServesRepeatedRenders) {
		SessionRig rig;
		const TrackID track = rig.AddTrack("Synth");
		const DeviceID rack = rig.AddDevice(track, "Rack");
		rig.AddPlugin(find::DeviceByID(rig.Get(), rack).device->GetRack()->chains[0]->id, VST2("Synth"));
		rig.AddDevice(track, "Limiter");
		rig.Apply([&](Draft& draft) { edits::AddMIDIClip(draft, track, 0.0, 4.0, "Clip", {MakeNote(0.0, 4.0)}); });
		const std::string project = PathText(rig.folder / "Song.msdaw");
		ASSERT_TRUE(rig.session.Save(TextPath(project)));
		const std::array<f32, 4> state = {1.0f, 0.2f, 0.0f, 0.0f};
		ASSERT_TRUE(WriteFileAtomic(rig.folder / "state.bin", {(const char*)state.data(), sizeof(state)}));

		Shell shell;
		const auto file = [&](const std::string& name) { return PathText(rig.folder / name); };
		const auto level = [&](const std::string& name) {
			Sample sample;
			EXPECT_TRUE(LoadSample(rig.folder / name, sample).ok) << name;
			EXPECT_EQ(sample.left.size(), 24000u) << name;
			return sample.left.empty() ? 0.0f : sample.left[12000];
		};
		const std::string output = shell.Run({"--serve"},
			"render\t" + file("early.wav") + "\t0\t1\n"
			"load\t" + project + "\n"
			"render\t" + file("a.wav") + "\t0\t1\n"
			"set\t0\t0.0.0\t1\t1\n"
			"render\t" + file("b.wav") + "\t0\t1\n"
			"text\t0\t0.0.0\t1\n"
			"save\t0\t0.0.0\t" + file("saved.bin") + "\n"
			"chunk\t0\t0.0.0\t" + file("state.bin") + "\r\n"
			"render\t" + file("c.wav") + "\t0\t1\n"
			"curve\t0\tTone\t0\t0.4\t2\t0.4\n"
			"render\t" + file("d.wav") + "\t0\t1\n"
			"mute\t0\t1\n"
			"render\t" + file("e.wav") + "\t0\t1\n"
			"set\t0\t5\t1\t1\n"
			"set\t0\t0.3.0\t1\t1\n"
			"curve\t0\tNothing\t0\t0\n"
			"dance\n"
			"set\t0\t0.0.0\t1\tloud\n"
			"set\tbass\t0.0.0\t1\t1\n"
			"set\t0\t0.x.0\t1\t1\n"
			"set\t0\t0.0.0\t-1\t1\n"
			"mute\t0\toff\n"
			"curve\t0\tTone\t0\t0.4\t2\n"
			"render\t" + file("f.wav") + "\t2\t1\n"
			"quit\n"
			"text\t0\t0.0.0\t1\n");
		EXPECT_EQ(output, "err\nok\nok\nok\nok\n=100.0\nok\nok\nok\nok\nok\nok\nok\nok\nerr\nerr\nerr\nerr\nerr\nerr\nerr\nerr\nerr\nerr\nerr\n");
		EXPECT_FALSE(std::filesystem::exists(rig.folder / "early.wav"));
		EXPECT_NEAR(level("a.wav"), 0.05f, 0.0001f);
		EXPECT_NEAR(level("b.wav"), 0.1f, 0.0001f);
		EXPECT_EQ(ReadFloats(file("saved.bin"))[1], 1.0f);
		EXPECT_NEAR(level("c.wav"), 0.02f, 0.0001f);
		EXPECT_NEAR(level("d.wav"), 0.04f, 0.0001f);
		EXPECT_EQ(level("e.wav"), 0.0f);
	}
}
