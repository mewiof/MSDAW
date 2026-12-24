#include "Base/File.h"
#include "Base/Process.h"
#include "Base/Text.h"
#include "Host/EditorWindow.h"
#include "Host/VST3Support.h"
#include "Input/Platform/Linux/LinuxMIDIPort.h"
#include "pluginterfaces/gui/iplugview.h"

#include <gtest/gtest.h>

#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <format>
#include <thread>

namespace daw::test {
	namespace sdk = Steinberg;

	TEST(LinuxText, ConvertsWindowsPaths) {
		EXPECT_EQ(TextPath("C:\\Samples\\Kick.wav").filename(), "Kick.wav");
		EXPECT_EQ(TextPath("\\\\Server\\Share\\Kick.wav").filename(), "Kick.wav");
		EXPECT_EQ(TextPath("/home/me/a\\b.wav").filename(), "a\\b.wav");
	}

	TEST(LinuxText, OldTextIsWindows1252) {
		EXPECT_EQ(CleanText("L\xE4rm \x80 \x99"), "Lärm € ™");
	}

	TEST(LinuxFile, KeepsLinksAndPermissions) {
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / std::format("msdaw-links-{}", getpid());
		std::filesystem::create_directories(folder / "Real");
		ASSERT_TRUE(WriteFileAtomic(folder / "Real" / "a.txt", "one"));
		chmod((folder / "Real" / "a.txt").c_str(), 0640);
		std::filesystem::create_symlink("Real/a.txt", folder / "a.txt");
		ASSERT_TRUE(WriteFileAtomic(folder / "a.txt", "two"));
		EXPECT_TRUE(std::filesystem::is_symlink(folder / "a.txt"));
		std::string text;
		ASSERT_TRUE(ReadFile(folder / "Real" / "a.txt", text));
		EXPECT_EQ(text, "two");
		EXPECT_EQ(std::filesystem::status(folder / "Real" / "a.txt").permissions(), (std::filesystem::perms)0640);
		EXPECT_FALSE(ReadFile(folder, text));
		std::filesystem::remove_all(folder);
	}

	TEST(LinuxProcess, ChecksProgramOfProcess) {
		EXPECT_TRUE(IsProcessRunning(GetProcessNumber()));
		EXPECT_FALSE(IsProcessRunning((u32)getppid()));
		EXPECT_FALSE(IsProcessRunning(0));
	}

	TEST(LinuxMIDI, ConvertsEvents) {
		snd_seq_event event = {};
		event.type = SNDRV_SEQ_EVENT_NOTEON;
		event.data.note.channel = 2;
		event.data.note.note = 60;
		event.data.note.velocity = 100;
		EXPECT_EQ(ReadSequencerEvent(event), 0x643C92u);
		event.type = SNDRV_SEQ_EVENT_NOTEOFF;
		EXPECT_EQ(ReadSequencerEvent(event), 0x643C82u);
		event = {};
		event.type = SNDRV_SEQ_EVENT_CONTROLLER;
		event.data.control.param = 64;
		event.data.control.value = 127;
		EXPECT_EQ(ReadSequencerEvent(event), 0x7F40B0u);
		event.type = SNDRV_SEQ_EVENT_PITCHBEND;
		event.data.control.value = 0;
		EXPECT_EQ(ReadSequencerEvent(event), 0x4000E0u);
		event.data.control.value = 8191;
		EXPECT_EQ(ReadSequencerEvent(event), 0x7F7FE0u);
		event.data.control.value = -8192;
		EXPECT_EQ(ReadSequencerEvent(event), 0x0000E0u);
		event.type = SNDRV_SEQ_EVENT_CLOCK;
		EXPECT_FALSE(ReadSequencerEvent(event).has_value());
	}

	namespace {
		class Watcher final : public sdk::U::ImplementsNonDestroyable<sdk::U::Directly<sdk::Linux::ITimerHandler, sdk::Linux::IEventHandler>> {
		public:
			explicit Watcher(sdk::Linux::IRunLoop& runLoop) : loop(runLoop) {}

			void PLUGIN_API onTimer() override {
				if (++timers == 3)
					loop.unregisterTimer(this);
			}
			void PLUGIN_API onFDIsSet(sdk::Linux::FileDescriptor file) override {
				char byte = 0;
				files += read(file, &byte, 1) == 1;
			}

			sdk::Linux::IRunLoop& loop;
			u32 timers = 0;
			u32 files = 0;
		};
	}

	TEST(LinuxRunLoop, CallsTimersAndFiles) {
		sdk::Linux::IRunLoop* loop = nullptr;
		ASSERT_EQ(vst3::GetHostContext()->queryInterface(sdk::Linux::IRunLoop::iid, (void**)&loop), sdk::kResultOk);
		Watcher watcher(*loop);
		int ends[2] = {};
		ASSERT_EQ(pipe(ends), 0);
		ASSERT_EQ(loop->registerTimer(&watcher, 1), sdk::kResultOk);
		ASSERT_EQ(loop->registerEventHandler(&watcher, ends[0]), sdk::kResultOk);
		const auto run = [] {
			for (u32 i = 0; i < 10; ++i) {
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
				EditorWindow::Update();
			}
		};
		run();
		EXPECT_EQ(watcher.timers, 3u);
		EXPECT_EQ(watcher.files, 0u);
		ASSERT_EQ(write(ends[1], "ab", 2), 2);
		run();
		EXPECT_EQ(watcher.files, 2u);
		EXPECT_EQ(loop->unregisterEventHandler(&watcher), sdk::kResultOk);
		EXPECT_NE(loop->unregisterEventHandler(&watcher), sdk::kResultOk);
		EXPECT_NE(loop->unregisterTimer(&watcher), sdk::kResultOk);
		close(ends[0]);
		close(ends[1]);
	}
}
