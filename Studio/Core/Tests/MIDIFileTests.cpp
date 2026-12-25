#include "Build.h"
#include "Format/MIDIFile.h"

#include <gtest/gtest.h>

#include <initializer_list>

namespace daw::test {
	static std::string Bytes(std::initializer_list<int> values) {
		std::string bytes;
		for (const int value : values)
			bytes += (char)(u8)value;
		return bytes;
	}

	static std::string Chunk(const std::string& mark, const std::string& content) {
		return mark + Bytes({(int)(content.size() >> 24), (int)(content.size() >> 16), (int)(content.size() >> 8), (int)content.size()}) + content;
	}

	static std::string File(int division, std::initializer_list<std::string> tracks) {
		std::string file = Chunk("MThd", Bytes({0, 1, 0, (int)tracks.size(), division >> 8, division}));
		for (const std::string& track : tracks)
			file += Chunk("MTrk", track);
		return file;
	}

	static std::string Describe(const std::vector<Note>& notes) {
		std::string text;
		for (const Note& note : notes)
			text += (text.empty() ? "" : " ") + std::format("{}@{:g}+{:g}v{}", note.pitch, note.start, note.duration, note.velocity);
		return text;
	}

	TEST(MIDIFile, ReadsNotesWithRunningStatus) {
		MIDIFile file;
		ASSERT_TRUE(ReadMIDIFile(File(96, {Bytes({0, 0x90, 60, 100, 48, 60, 0, 0, 64, 80, 0x81, 0x40, 64, 0, 0, 0xFF, 0x2F, 0})}), file));
		ASSERT_EQ(file.tracks.size(), 1u);
		EXPECT_EQ(Describe(file.tracks[0].notes), "60@0+0.5v100 64@0.5+2v80");
		EXPECT_EQ(file.length, 2.5);
		EXPECT_EQ(file.bpm, 0.0);
	}

	TEST(MIDIFile, EndMarkIsTheLength) {
		MIDIFile file;
		ASSERT_TRUE(ReadMIDIFile(File(1, {Bytes({0, 0x90, 60, 100, 1, 0x80, 60, 0, 3, 0xFF, 0x2F, 0}), Bytes({5, 0xFF, 0x2F, 0})}), file));
		EXPECT_EQ(file.length, 5.0);
		EXPECT_EQ(file.tracks.size(), 1u);
		ASSERT_TRUE(ReadMIDIFile(File(1, {Bytes({0, 0x90, 60, 100, 1, 0x80, 60, 0, 0xFF, 0x7F})}), file));
		EXPECT_EQ(file.length, 1.0);
	}

	TEST(MIDIFile, RunningStatusOutlivesTexts) {
		MIDIFile file;
		ASSERT_TRUE(ReadMIDIFile(File(1, {Bytes({0, 0xFF, 0x03, 5, 'B', 'a', 's', 's', 0, 0, 0x90, 60, 100, 1, 0xFF, 0x01, 1, 'x', 0, 60, 0, 0, 64, 80, 1, 64, 0, 0, 0xFF, 0x2F, 0})}), file));
		ASSERT_EQ(file.tracks.size(), 1u);
		EXPECT_EQ(Describe(file.tracks[0].notes), "60@0+1v100 64@1+1v80");
		EXPECT_EQ(file.tracks[0].name, "Bass");
	}

	TEST(MIDIFile, ReadsRepeatedAndHangingNotes) {
		MIDIFile file;
		ASSERT_TRUE(ReadMIDIFile(File(1, {Bytes({0, 0x90, 60, 100, 1, 0x90, 60, 90, 2, 0xFF, 0x2F, 0})}), file));
		EXPECT_EQ(Describe(file.tracks[0].notes), "60@0+1v100 60@1+2v90");
	}

	TEST(MIDIFile, MergesTracksWithNotes) {
		const std::string tempo = Bytes({0, 0xFF, 0x03, 4, 'S', 'o', 'n', 'g', 0, 0xFF, 0x51, 3, 0x07, 0xA1, 0x20, 0, 0xFF, 0x2F, 0});
		const std::string a = Bytes({0, 0xFF, 0x03, 4, 'B', 'a', 's', 's', 2, 0x90, 40, 100, 1, 0x80, 40, 0, 0, 0xFF, 0x2F, 0});
		const std::string b = Bytes({0, 0xF0, 3, 1, 2, 0xF7, 0, 0xB1, 7, 100, 0, 0xC1, 5, 0, 0x91, 70, 100, 1, 0x81, 70, 0});
		MIDIFile file;
		ASSERT_TRUE(ReadMIDIFile(File(1, {tempo, a, b}), file));
		ASSERT_EQ(file.tracks.size(), 2u);
		EXPECT_EQ(file.tracks[0].name, "Bass");
		EXPECT_EQ(file.bpm, 120.0);
		EXPECT_EQ(Describe(MergeTracks(file)), "70@0+1v100 40@2+1v100");
	}

	TEST(MIDIFile, ReadsSMPTETime) {
		MIDIFile file;
		ASSERT_TRUE(ReadMIDIFile(File(0xE728, {Bytes({0, 0x90, 60, 100, 0x87, 0x68, 0x80, 60, 0})}), file));
		EXPECT_NEAR(file.tracks[0].notes[0].duration, 2.0, 1e-9);
	}

	TEST(MIDIFile, DamagedFilesDontCrash) {
		MIDIFile file;
		EXPECT_FALSE(ReadMIDIFile("", file));
		EXPECT_FALSE(ReadMIDIFile("RIFFxxxx", file));
		const std::string whole = File(96, {Bytes({0, 0x90, 60, 100, 48, 0x80, 60, 0, 0, 0xFF, 0x2F, 0})});
		for (usize size = 0; size < whole.size(); ++size)
			ReadMIDIFile(whole.substr(0, size), file);
		std::string lying = whole;
		lying[18] = (char)0x7F;
		ASSERT_TRUE(ReadMIDIFile(lying, file));
	}

	TEST(MIDIFile, RoundTrips) {
		const std::vector<Note> notes = {MakeNote(0.0, 1.0, 60, 100), MakeNote(1.0, 0.5, 60, 50), MakeNote(300.25, 40.0, 127, 1)};
		MIDIFile file;
		ASSERT_TRUE(ReadMIDIFile(WriteMIDIFile(notes, "Name", 133.0), file));
		EXPECT_EQ(Describe(file.tracks[0].notes), Describe(notes));
		EXPECT_EQ(file.tracks[0].name, "Name");
		EXPECT_NEAR(file.bpm, 133.0, 1e-3);
	}
}
