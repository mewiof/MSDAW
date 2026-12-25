#include "Base/Background.h"
#include "Base/File.h"
#include "Base/JSON.h"
#include "Base/Notices.h"
#include "Base/Process.h"
#include "Base/Queue.h"
#include "Base/Text.h"
#include "Model/Pitch.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <random>
#include <thread>

namespace daw {
	TEST(JSON, RoundTripsAllValueKinds) {
		JSONWriter writer;
		writer.BeginObject();
		writer.Field("name", "a \"quoted\" \\ name\nwith a \x01 control").Field("on", true).Field("off", false);
		writer.Field("whole", (i64)9007199254740991).Field("tenth", 0.1).Field("float", 0.1f);
		writer.Key("list").BeginArray(true).Value(1).Value(-2.5).Value("x").EndArray();
		writer.Key("nested").BeginArray().BeginObject().Field("k", 1).EndObject().BeginObject().EndObject().EndArray();
		writer.EndObject();

		JSONValue value;
		const Status status = JSONValue::Parse(writer.GetText(), value);
		ASSERT_TRUE(status) << status.message;
		EXPECT_EQ(value["name"].AsString(), "a \"quoted\" \\ name\nwith a \x01 control");
		EXPECT_TRUE(value["on"].AsBool());
		EXPECT_FALSE(value["off"].AsBool(true));
		EXPECT_EQ(value["whole"].AsInteger(), 9007199254740991);
		EXPECT_EQ(value["tenth"].AsNumber(), 0.1);
		EXPECT_EQ(value["float"].AsFloat(), 0.1f);
		ASSERT_EQ(value["list"].Items().size(), 3u);
		EXPECT_EQ(value["list"].At(1).AsNumber(), -2.5);
		EXPECT_EQ(value["nested"].At(0)["k"].AsInteger(), 1);
		EXPECT_TRUE(value["nested"].At(1).IsObject());
	}

	TEST(JSON, NumbersRoundTrip) {
		std::mt19937_64 random(7);
		for (u32 i = 0; i < 2000; ++i) {
			const f64 number = std::ldexp((f64)random(), (int)(random() % 200) - 150);
			const f32 single = (f32)std::ldexp((f64)(random() >> 40), (int)(random() % 60) - 40);
			JSONWriter writer;
			writer.BeginArray(true).Value(number).Value(single).EndArray();
			JSONValue value;
			ASSERT_TRUE(JSONValue::Parse(writer.GetText(), value));
			ASSERT_EQ(value.At(0).AsNumber(), number);
			ASSERT_EQ(value.At(1).AsFloat(), single);
		}
	}

	TEST(JSON, MissingEntriesUseFallback) {
		JSONValue value;
		ASSERT_TRUE(JSONValue::Parse("{\"a\": \"text\"}", value));
		EXPECT_EQ(value["b"]["c"].At(3).AsNumber(4.0), 4.0);
		EXPECT_EQ(value["a"].AsNumber(5.0), 5.0);
		EXPECT_EQ(value["a"].AsInteger(6), 6);
	}

	TEST(JSON, ErrorsHaveLineNumber) {
		JSONValue value;
		for (const char* text : {"", "{", "[1,", "{\"a\" 1}", "[1] x", "\"open", "{\"a\": }", "nope", "[1e999]", "\"\\q\""})
			EXPECT_FALSE(JSONValue::Parse(text, value)) << text;
		const Status status = JSONValue::Parse("{\n\t\"a\": 1,\n\t\"b\": ?\n}", value);
		EXPECT_NE(status.message.find("line 3"), std::string::npos) << status.message;
		EXPECT_FALSE(JSONValue::Parse(std::string(100000, '['), value));
	}

	TEST(JSON, UnicodeEscapesBecomeUTF8) {
		JSONValue value;
		ASSERT_TRUE(JSONValue::Parse("\"\\u00e9\\u20ac\\ud83d\\ude00\"", value));
		EXPECT_EQ(value.AsString(), "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
	}

	TEST(JSON, HalvesOfPairsBecomeQuestionMarks) {
		const std::string unknown = "\xEF\xBF\xBD";
		const std::pair<const char*, std::string> cases[] = {
			{"\"a\\ud83d\"", "a" + unknown},
			{"\"\\ud83db\"", unknown + "b"},
			{"\"\\ude00\\ud83d\"", unknown + unknown},
			{"\"\\ud83d\\u0041\"", unknown + "A"},
			{"\"\\ud83d\\ud83d\\ude00\"", unknown + "\xF0\x9F\x98\x80"}};
		for (const auto& [text, expected] : cases) {
			JSONValue value;
			ASSERT_TRUE(JSONValue::Parse(text, value)) << text;
			EXPECT_EQ(value.AsString(), expected) << text;
		}
	}

	TEST(JSON, NonFiniteNumbersBecomeZero) {
		JSONWriter writer;
		writer.BeginArray(true).Value(std::numeric_limits<f64>::quiet_NaN()).Value(std::numeric_limits<f32>::infinity()).EndArray();
		EXPECT_EQ(writer.GetText(), "[0, 0]");
	}

	TEST(Text, Base64RoundTripsAllLengths) {
		std::mt19937 random(1);
		for (usize size = 0; size < 70; ++size) {
			std::vector<u8> bytes(size);
			for (u8& byte : bytes)
				byte = (u8)random();
			std::vector<u8> back;
			ASSERT_TRUE(DecodeBase64(EncodeBase64(bytes), back));
			ASSERT_EQ(back, bytes);
		}
		std::vector<u8> out;
		EXPECT_FALSE(DecodeBase64("ab!d", out));
		EXPECT_TRUE(DecodeBase64("TWFu\r\nTWE=", out));
		EXPECT_EQ(std::string(out.begin(), out.end()), "ManMa");
	}

	TEST(Text, PathsRoundTripUnicode) {
		const std::string text = "C:/M\xC3\xBCsik/\xE6\x97\xA5\xE6\x9C\xAC.wav";
		EXPECT_EQ(PathText(TextPath(text)), text);
	}

	TEST(Text, UTF16RoundTrips) {
		const std::string text = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
		EXPECT_EQ(ToUTF16(text), u"a\u00E9\u20AC\U0001F600");
		EXPECT_EQ(ToUTF8(ToUTF16(text)), text);
		EXPECT_EQ(ToUTF8(std::u16string{0xD800, u'a', 0xDC00}), "\xEF\xBF\xBD" "a\xEF\xBF\xBD");
	}

	TEST(Text, InvalidUTF8UsesSystemCodePage) {
		EXPECT_EQ(CleanText("Kick \xC3\xA4"), "Kick \xC3\xA4");
		for (const char* broken : {"\xE4", "\xC3", "\xC0\x80", "\xE0\x80\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xFF"}) {
			EXPECT_NE(CleanText(broken), broken);
			EXPECT_EQ(CleanText(CleanText(broken)), CleanText(broken));
		}
	}

	TEST(Text, MatchesAllWords) {
		EXPECT_EQ(SplitWords("  Hard  KICK\t2 "), (std::vector<std::string>{"hard", "kick", "2"}));
		EXPECT_TRUE(SplitWords("   ").empty());
		EXPECT_TRUE(HasWords("kick 02 hard", SplitWords("Hard ki")));
		EXPECT_FALSE(HasWords("kick 02 soft", SplitWords("Hard ki")));
		EXPECT_TRUE(HasWords("anything", {}));
	}

	TEST(Pitch, NamesAndFrequencies) {
		EXPECT_EQ(GetPitchName(60), "C4");
		EXPECT_EQ(GetPitchName(0), "C-1");
		EXPECT_EQ(GetPitchName(70), "A#4");
		EXPECT_TRUE(IsWhiteKey(64));
		EXPECT_FALSE(IsWhiteKey(61));
		EXPECT_EQ(DescribeFrequency(440.0), "A4");
		EXPECT_EQ(DescribeFrequency(445.0), "A4 +20");
		EXPECT_EQ(DescribeFrequency(65.0), "C2 -11");
		EXPECT_EQ(DescribeFrequency(0.0), "");
	}

	TEST(Text, UniqueNameSkipsTakenNumbers) {
		const std::vector<std::string> used = {"Lead", "Lead 2"};
		const auto taken = [&](const std::string& name) { return std::find(used.begin(), used.end(), name) != used.end(); };
		EXPECT_EQ(UniqueName("Bass", taken), "Bass");
		EXPECT_EQ(UniqueName("Lead", taken), "Lead 3");
	}

	TEST(File, AtomicWriteLeavesNoTemporaryFile) {
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / TextPath("msdaw-t\u00e4st");
		std::filesystem::remove_all(folder);
		std::filesystem::create_directories(folder);
		const std::filesystem::path path = folder / "a.txt";
		ASSERT_TRUE(WriteFileAtomic(path, "one"));
		const FileStamp first = GetFileStamp(path);
		ASSERT_TRUE(WriteFileAtomic(path, "second"));
		std::string text;
		ASSERT_TRUE(ReadFile(path, text));
		EXPECT_EQ(text, "second");
		EXPECT_NE(first, GetFileStamp(path));
		EXPECT_EQ(std::distance(std::filesystem::directory_iterator(folder), {}), 1);

		const Status status = WriteFileAtomic(folder / "missing" / "a.txt", "x");
		EXPECT_FALSE(status);
		EXPECT_FALSE(status.message.empty());
		EXPECT_FALSE(ReadFile(folder / "none", text));
		std::filesystem::remove_all(folder);
	}

	TEST(File, LongestPathsCanBeWritten) {
		const std::filesystem::path folder = std::filesystem::temp_directory_path() / "msdaw-long";
		std::filesystem::create_directories(folder);
		const usize used = folder.native().size() + 1;
		const std::filesystem::path path = folder / (std::string(259 - used - 4, 'n') + ".txt");
		const Status status = WriteFileAtomic(path, "x");
		EXPECT_TRUE(status) << status.message;
		EXPECT_EQ(GetTemporaryPath("a/Song.msdaw"), std::filesystem::path("a/Song.msda~"));
		EXPECT_EQ(GetTemporaryPath("a/Song~"), std::filesystem::path("a/Song_"));
		std::filesystem::remove_all(folder);
	}

	TEST(Process, HasStart) {
		const u64 start = GetProcessStart(GetProcessNumber());
		EXPECT_NE(start, 0u);
		EXPECT_EQ(GetProcessStart(GetProcessNumber()), start);
		EXPECT_EQ(GetProcessStart(0xFFFFFFF0), 0u);
		EXPECT_TRUE(IsProcessRunning(GetProcessNumber()));
	}

	TEST(Queue, KeepsOrderBetweenThreads) {
		RingQueue<u32, 64> queue;
		constexpr u32 kCount = 200000;
		std::thread writer([&] {
			for (u32 i = 0; i < kCount;) {
				if (queue.Push(i))
					++i;
				else
					std::this_thread::yield();
			}
		});
		u32 expected = 0;
		while (expected < kCount) {
			u32 item = 0;
			if (!queue.Pop(item)) {
				std::this_thread::yield();
				continue;
			}
			ASSERT_EQ(item, expected);
			++expected;
		}
		writer.join();
		u32 item = 0;
		EXPECT_FALSE(queue.Pop(item));
	}

	TEST(Queue, PushFailsWhenFull) {
		RingQueue<u32, 4> queue;
		for (u32 i = 0; i < 4; ++i)
			EXPECT_TRUE(queue.Push(i));
		EXPECT_FALSE(queue.Push(4));
		ASSERT_NE(queue.Peek(), nullptr);
		EXPECT_EQ(*queue.Peek(), 0u);
		u32 item = 0;
		EXPECT_TRUE(queue.Pop(item));
		EXPECT_TRUE(queue.Push(4));
	}

	TEST(Text, JoinsWrappedLines) {
		using Lines = std::vector<std::string>;
		EXPECT_EQ(WrapLines("one\r\ntwo\n\nthree", 10), (Lines{"one", "two", "", "three"}));
		EXPECT_EQ(WrapLines("some words in a row", 10), (Lines{"some words", "in a row"}));
		EXPECT_EQ(WrapLines("aaaaabbbbbcc", 5), (Lines{"aaaaa", "bbbbb", "cc"}));
		EXPECT_EQ(WrapLines("ab\xC3\xA4", 3), (Lines{"ab", "\xC3\xA4"}));
		EXPECT_TRUE(WrapLines("", 10).empty());
	}

	TEST(Notices, SplitsIntoSections) {
		const std::string rule(76, '=');
		const std::string file = "NOTICES\r\n\n" + rule + "\r\n1. First -> 2.14.3\r\n" + rule + "\r\n\r\nLicense: Own License (OL), elected\r\n         over another\r\n\r\nWhere: draws. Linked\r\n       into it\r\n\r\nThe text\r\n\r\n" + rule + "\r\nALTERNATIVE 1\r\n" + rule + "\r\n1. A clause\r\n\r\n" + rule + "\n12. Second -> derived\n" + rule + "\n\nLicense: MIT\n\nPermission\n";
		const std::vector<Notice> notices = SplitNotices(file);
		ASSERT_EQ(notices.size(), 2u);
		EXPECT_EQ(notices[0].name, "First");
		EXPECT_EQ(notices[0].version, "2.14.3");
		EXPECT_EQ(notices[0].license, "Own License (OL), elected over another");
		EXPECT_EQ(notices[0].role, "draws. Linked into it");
		EXPECT_EQ(notices[0].text, "The text\n\n" + rule + "\nALTERNATIVE 1\n" + rule + "\n1. A clause");
		EXPECT_EQ(notices[1].name, "Second");
		EXPECT_EQ(notices[1].version, "derived");
		EXPECT_EQ(notices[1].role, "");
		EXPECT_EQ(notices[1].text, "Permission");
		EXPECT_TRUE(SplitNotices("").empty());
	}

	TEST(Background, FinishesInPump) {
		Background background;
		const std::thread::id main = std::this_thread::get_id();
		std::thread::id worked;
		u32 result = 0;
		background.Run([&] { worked = std::this_thread::get_id(); return 41; },
					   [&](int value) {
						   EXPECT_EQ(std::this_thread::get_id(), main);
						   result = (u32)value;
						   background.Run([] { return 1; }, [&](int more) { result += (u32)more; });
					   });
		background.Drain();
		EXPECT_NE(worked, main);
		EXPECT_EQ(result, 42u);
	}
}
