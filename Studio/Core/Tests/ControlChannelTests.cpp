#include "Control/ControlCommands.h"
#include "Control/ControlServer.h"
#include "SessionRig.h"

#include <set>

namespace daw::test {
	namespace {
		std::string Quote(const std::filesystem::path& path) { return ToUTF8(path.generic_u16string()); }

		struct ControlTest : ::testing::Test {
			SessionRig rig;
			ControlCommands commands{rig.session};
			std::string error;

			std::string Answer(const std::string& message) {
				std::optional<std::string> answer = commands.Answer(message);
				for (; !answer; answer = commands.Answer(message))
					rig.session.GetBackground().Drain();
				return *answer;
			}
			JSONValue Ask(const std::string& method, const std::string& params = "{}") {
				const std::string answer = Answer(std::format("{{\"jsonrpc\": \"2.0\", \"id\": 7, \"method\": \"{}\", \"params\": {}}}", method, params));
				EXPECT_EQ(answer.find('\n'), std::string::npos);
				JSONValue value;
				EXPECT_TRUE(JSONValue::Parse(answer, value)) << answer;
				EXPECT_EQ(value["id"].AsInteger(), 7);
				error = value["error"]["message"].AsString();
				code = value["error"]["code"].AsInteger();
				return value["result"];
			}
			u64 AddTrack(const std::string& name) { return (u64)Ask("track.add", std::format("{{\"name\": \"{}\"}}", name))["track"].AsInteger(); }

			i64 code = 0;
		};
	}

	TEST_F(ControlTest, ReportsInvalidMessages) {
		const auto getCode = [&](const std::string& message) {
			JSONValue value;
			EXPECT_TRUE(JSONValue::Parse(Answer(message), value));
			return value["error"]["code"].AsInteger();
		};
		EXPECT_EQ(getCode("{\"id\": 1,"), -32700);
		EXPECT_EQ(getCode("{\"id\": 1}"), -32600);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"song.sing\"}"), -32601);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"transport.seek\"}"), -32602);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"transport.seek\", \"params\": {\"beat\": \"four\"}}"), -32602);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"transport.seek\", \"params\": {\"beat\": 4, \"bar\": 1}}"), -32602);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"project.undo\"}"), -32000);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"app.info\", \"params\": [1]}"), -32602);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"app.info\", \"params\": \"now\"}"), -32602);
		EXPECT_EQ(getCode("{\"id\": 1, \"method\": \"app.info\", \"params\": []}"), 0);
		EXPECT_EQ(Answer("{\"method\": \"transport.seek\", \"params\": {\"beat\": 4}}"), "");
		EXPECT_EQ(rig.GetDocument().view.selectionStart, 4.0);
		EXPECT_EQ(Ask("app.info")["marker"].AsNumber(), 4.0);
		EXPECT_NE(Answer("{\"id\": \"a\", \"method\": \"app.info\"}").find("\"id\": \"a\""), std::string::npos);
	}

	TEST_F(ControlTest, ChecksListItems) {
		AddTrack("Bass");
		const auto fails = [&](const std::string& method, const std::string& params) {
			const usize step = rig.GetStep();
			Ask(method, params);
			EXPECT_EQ(code, -32602) << params;
			EXPECT_EQ(rig.GetStep(), step) << params;
			return error;
		};
		const auto addNotes = [&](const std::string& notes) { return fails("clip.addNotes", "{\"track\": \"Bass\", \"start\": 0, \"length\": 4, \"notes\": " + notes + "}"); };
		EXPECT_EQ(addNotes("[{\"pitch\": 40}, {\"pitch\": \"C3\"}]"), "clip.addNotes notes[1] needs \"pitch\" as integer");
		EXPECT_EQ(addNotes("[60]"), "clip.addNotes notes[0] must be an object");
		EXPECT_EQ(addNotes("[null]"), "clip.addNotes notes[0] must be an object");
		EXPECT_EQ(addNotes("[{\"note\": 40}]"), "clip.addNotes notes[0] has no \"note\"");
		const auto draw = [&](const std::string& points) { return fails("automation.set", "{\"owner\": \"Bass\", \"parameter\": \"Volume\", \"points\": " + points + "}"); };
		EXPECT_EQ(draw("[{\"beat\": \"4\", \"value\": 0}]"), "automation.set points[0] needs \"beat\" as number");
		EXPECT_EQ(draw("[{\"beat\": 4}]"), "automation.set points[0] needs \"value\"");
	}

	TEST_F(ControlTest, RefusedCallsChangeNothing) {
		AddTrack("Bass");
		Ask("track.set", "{\"track\": \"Bass\", \"color\": \"#102030\"}");
		const usize step = rig.GetStep();
		Ask("track.set", "{\"track\": \"Bass\", \"color\": \"red\", \"name\": \"Red\"}");
		EXPECT_EQ(code, -32602);
		Ask("transport.tempo", "{\"bpm\": 90, \"numerator\": 99}");
		EXPECT_EQ(error, "unsupported time signature");
		Ask("export.start", "{\"path\": \"Song.wav\", \"end\": 1, \"sampleRate\": 1}");
		EXPECT_EQ(code, -32602);
		EXPECT_FALSE(rig.session.IsExporting());
		EXPECT_EQ(rig.GetStep(), step);
		EXPECT_EQ(rig.Get().bpm, 120.0);
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["color"].AsString(), "#102030");
		Ask("track.set", "{\"track\": \"Bass\", \"color\": \"\"}");
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["color"].AsString(), "");
	}

	TEST_F(ControlTest, TempoIsOneStep) {
		const usize step = rig.GetStep();
		Ask("transport.tempo", "{\"bpm\": 90, \"numerator\": 3}");
		EXPECT_EQ(rig.GetStep(), step + 1);
		EXPECT_EQ(rig.Get().bpm, 90.0);
		EXPECT_EQ(rig.Get().signature, (TimeSignature{3, 4}));
		Ask("automation.set", "{\"owner\": \"Master\", \"parameter\": \"BPM\", \"points\": [{\"beat\": 0, \"value\": 150}]}");
		ASSERT_EQ(error, "");
		Ask("transport.tempo", "{\"bpm\": 100}");
		EXPECT_EQ(error, "the tempo is automated (see automation.set)");
		EXPECT_EQ(rig.Get().bpm, 90.0);
	}

	TEST_F(ControlTest, BeatsHaveLimits) {
		AddTrack("Bass");
		Ask("transport.seek", "{\"beat\": 1e300}");
		EXPECT_EQ(Ask("app.info")["marker"].AsNumber(), 1e6);
		Ask("clip.addNotes", "{\"track\": \"Bass\", \"start\": 1e17, \"length\": 1e17}");
		const JSONValue clip = Ask("project.get")["tracks"].At(0)["clips"].At(0);
		EXPECT_EQ(clip["start"].AsNumber(), 1e6);
		EXPECT_EQ(clip["length"].AsNumber(), 1e6);
	}

	TEST_F(ControlTest, ListsMethods) {
		std::set<std::string> names;
		const JSONValue methods = Ask("rpc.methods");
		for (const JSONValue& method : methods.Items()) {
			EXPECT_TRUE(names.insert(method["name"].AsString()).second) << method["name"].AsString();
			EXPECT_FALSE(method["description"].AsString().empty()) << method["name"].AsString();
			for (const JSONValue& argument : method["arguments"].Items()) {
				static const std::set<std::string> kTypes = {"", "string", "number", "integer", "boolean", "array", "object"};
				EXPECT_TRUE(kTypes.contains(argument["type"].AsString())) << method["name"].AsString();
			}
		}
		EXPECT_EQ(names.size(), ControlCommands::GetMethods().size());
		EXPECT_TRUE(names.contains("project.get"));
	}

	TEST_F(ControlTest, BuildsSong) {
		const u64 bass = AddTrack("Bass");
		Ask("track.set", std::format("{{\"track\": {}, \"volumeDb\": -6, \"pan\": 0.5, \"mute\": true, \"color\": \"#102030\"}}", bass));
		EXPECT_EQ(error, "");
		const JSONValue clip = Ask("clip.addNotes", "{\"track\": \"bass\", \"start\": 4, \"length\": 8, \"notes\": [{\"start\": 0, \"length\": 0.5, \"pitch\": 36, \"velocity\": 90}, {\"start\": 1, \"pitch\": 38}]}");
		ASSERT_EQ(error, "");
		Ask("clip.set", std::format("{{\"clip\": {}, \"start\": 2, \"length\": 4, \"name\": \"Riff\"}}", clip["clip"].AsInteger()));
		Ask("transport.tempo", "{\"bpm\": 174, \"numerator\": 3}");
		EXPECT_EQ(error, "");

		const JSONValue song = Ask("project.get");
		EXPECT_EQ(song["bpm"].AsNumber(), 174.0);
		EXPECT_EQ(song["signature"].At(0).AsInteger(), 3);
		EXPECT_EQ(song["end"].AsNumber(), 6.0);
		const JSONValue& track = song["tracks"].At(0);
		EXPECT_EQ(track["name"].AsString(), "Bass");
		EXPECT_EQ(track["volumeDb"].AsNumber(), -6.0);
		EXPECT_EQ(track["pan"].AsNumber(), 0.5);
		EXPECT_TRUE(track["mute"].AsBool());
		EXPECT_EQ(track["color"].AsString(), "#102030");
		EXPECT_EQ(track["clips"].At(0)["name"].AsString(), "Riff");
		EXPECT_EQ(track["clips"].At(0)["start"].AsNumber(), 2.0);
		EXPECT_EQ(track["clips"].At(0)["length"].AsNumber(), 4.0);

		const JSONValue notes = Ask("clip.get", std::format("{{\"clip\": {}}}", clip["clip"].AsInteger()));
		ASSERT_EQ(notes["content"].Items().size(), 2u);
		EXPECT_EQ(notes["content"].At(1)["pitch"].AsInteger(), 38);
		EXPECT_EQ(notes["content"].At(1)["length"].AsNumber(), 1.0);
		Ask("clip.setNotes", std::format("{{\"clip\": {}, \"notes\": [{{\"start\": 3, \"pitch\": 40}}]}}", clip["clip"].AsInteger()));
		EXPECT_EQ(Ask("clip.get", std::format("{{\"clip\": {}}}", clip["clip"].AsInteger()))["content"].Items().size(), 1u);

		EXPECT_EQ(Ask("project.undo")["undone"].AsString(), "Change Notes");
		EXPECT_EQ(Ask("clip.get", std::format("{{\"clip\": {}}}", clip["clip"].AsInteger()))["content"].Items().size(), 2u);
		Ask("project.redo");
		Ask("clip.remove", std::format("{{\"clip\": {}}}", clip["clip"].AsInteger()));
		Ask("track.remove", "{\"track\": \"Bass\"}");
		EXPECT_EQ(error, "");
		EXPECT_TRUE(rig.Get().tracks.empty());
		Ask("track.remove", "{\"track\": \"Bass\"}");
		EXPECT_EQ(error, "no track \"Bass\"");
	}

	TEST_F(ControlTest, SetsDeviceParameters) {
		AddTrack("Bass");
		const u64 crusher = (u64)Ask("device.add", "{\"owner\": \"Bass\", \"type\": \"Bit Crusher\"}")["device"].AsInteger();
		const u64 rack = (u64)Ask("device.add", "{\"owner\": \"Bass\", \"type\": \"Rack\", \"index\": 0}")["device"].AsInteger();
		ASSERT_EQ(error, "");
		Ask("device.set", std::format("{{\"device\": {}, \"values\": {{\"Bits\": 8, \"drive db\": \"12 dB\", \"#1\": 99}}, \"name\": \"Dirt\"}}", crusher));
		EXPECT_EQ(error, "");
		const JSONValue device = Ask("device.get", std::format("{{\"device\": {}}}", crusher));
		EXPECT_EQ(device["title"].AsString(), "Dirt");
		ASSERT_EQ(device["parameters"].Items().size(), 3u);
		EXPECT_EQ(device["parameters"].At(0)["value"].AsNumber(), 8.0);
		EXPECT_EQ(device["parameters"].At(1)["value"].AsNumber(), 40.0);
		EXPECT_EQ(device["parameters"].At(2)["value"].AsNumber(), 12.0);
		EXPECT_EQ(Ask("device.get", std::format("{{\"device\": {}, \"filter\": \"down\"}}", crusher))["parameters"].Items().size(), 1u);

		const usize step = rig.GetStep();
		Ask("device.set", std::format("{{\"device\": {}, \"values\": {{\"Bits\": 4, \"Shine\": 1}}}}", crusher));
		EXPECT_EQ(error, "no parameter \"Shine\"");
		EXPECT_EQ(rig.GetStep(), step);

		const JSONValue song = Ask("project.get");
		const JSONValue& devices = song["tracks"].At(0)["devices"];
		ASSERT_EQ(devices.Items().size(), 2u);
		EXPECT_EQ((u64)devices.At(0)["id"].AsInteger(), rack);
		Ask("device.add", std::format("{{\"owner\": {}, \"type\": \"Limiter\"}}", devices.At(0)["chains"].At(0)["id"].AsInteger()));
		EXPECT_EQ(error, "");
		Ask("device.add", std::format("{{\"owner\": {}, \"type\": \"Limiter\"}}", rack));
		EXPECT_EQ(error, "can't add it there");
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["devices"].At(0)["chains"].At(0)["devices"].At(0)["type"].AsString(), "Limiter");
		Ask("device.remove", std::format("{{\"device\": {}}}", rack));
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["devices"].Items().size(), 1u);
	}

	TEST_F(ControlTest, DrawsAutomation) {
		AddTrack("Bass");
		Ask("automation.set", "{\"owner\": \"Bass\", \"parameter\": \"Volume\", \"points\": [{\"beat\": 0, \"value\": -12}, {\"beat\": 4, \"value\": \"-3 dB\", \"tension\": 0.5}]}");
		ASSERT_EQ(error, "");
		const JSONValue points = Ask("automation.get", "{\"owner\": \"Bass\", \"parameter\": \"Volume\"}")["points"];
		ASSERT_EQ(points.Items().size(), 2u);
		EXPECT_EQ(points.At(1)["value"].AsNumber(), -3.0);
		EXPECT_EQ(points.At(1)["tension"].AsNumber(), 0.5);
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["automated"].At(0).AsString(), "Volume");
		Ask("automation.set", "{\"owner\": \"Bass\", \"parameter\": \"Volume\", \"points\": []}");
		EXPECT_TRUE(Ask("automation.get", "{\"owner\": \"Bass\", \"parameter\": \"Volume\"}")["points"].Items().empty());
		Ask("automation.set", "{\"owner\": \"Bass\", \"parameter\": \"Shine\", \"points\": []}");
		EXPECT_EQ(error, "no parameter \"Shine\"");
	}

	TEST_F(ControlTest, AddsAndExportsFiles) {
		AddTrack("Bass");
		const std::string tone = Quote(rig.MakeFile("Tone.wav"));
		Ask("clip.addFile", std::format("{{\"track\": \"Bass\", \"start\": 0, \"path\": \"{}\"}}", tone));
		ASSERT_EQ(error, "");
		Ask("clip.addFile", "{\"track\": \"Bass\", \"start\": 0, \"path\": \"C:/Gone.wav\"}");
		EXPECT_NE(error, "");

		const std::string song = Quote(rig.folder / "Song.wav");
		Ask("export.start", std::format("{{\"path\": \"{}\", \"bits\": 32, \"end\": 1}}", song));
		ASSERT_EQ(error, "");
		EXPECT_TRUE(Ask("export.status")["running"].AsBool());
		Ask("transport.play");
		EXPECT_EQ(error, "wait until the export is done");
		rig.FinishExport();
		const JSONValue status = Ask("export.status");
		EXPECT_FALSE(status["running"].AsBool());
		EXPECT_TRUE(status["ok"].AsBool());
		EXPECT_NEAR(status["peak"].AsNumber(), 0.5, 0.01);

		const std::string file = Quote(rig.folder / "Song.msdaw");
		Ask("project.save");
		EXPECT_NE(error, "");
		Ask("project.new");
		EXPECT_NE(error, "");
		Ask("project.save", std::format("{{\"path\": \"{}\"}}", file));
		EXPECT_EQ(error, "");
		Ask("project.new");
		EXPECT_EQ(error, "");
		EXPECT_TRUE(Ask("project.get")["tracks"].Items().empty());
		AddTrack("Other");
		Ask("project.open", std::format("{{\"path\": \"{}\"}}", file));
		EXPECT_NE(error, "");
		Ask("project.open", std::format("{{\"path\": \"{}\", \"discard\": true}}", file));
		EXPECT_EQ(error, "");
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["name"].AsString(), "Bass");
	}

	TEST_F(ControlTest, ChangedFilesLoadAgain) {
		AddTrack("Bass");
		const auto add = [&] {
			Ask("clip.addFile", std::format("{{\"track\": \"Bass\", \"start\": 0, \"path\": \"{}\"}}", Quote(rig.folder / "Tone.wav")));
			return error.empty() ? Ask("project.get")["tracks"].At(0)["clips"].At(0)["lengthSeconds"].AsNumber() : 0.0;
		};
		EXPECT_EQ(add(), 0.0);
		rig.MakeFile("Tone.wav", 0.5);
		EXPECT_EQ(add(), 0.5);
		rig.MakeFile("Tone.wav", 2.0);
		EXPECT_EQ(add(), 2.0);
	}

	TEST_F(ControlTest, ForgottenFileLoadsAgain) {
		AddTrack("Bass");
		rig.MakeFile("Tone.wav", 0.5);
		const std::string message = std::format("{{\"id\": 1, \"method\": \"clip.addFile\", \"params\": {{\"track\": \"Bass\", \"start\": 0, \"path\": \"{}\"}}}}", Quote(rig.folder / "Tone.wav"));
		EXPECT_FALSE(commands.Answer(message));
		rig.session.GetSamples().Trim({});
		EXPECT_FALSE(commands.Answer(message));
		rig.session.GetBackground().Drain();
		EXPECT_NE(commands.Answer(message).value_or("").find("\"clip\""), std::string::npos);
	}

	TEST_F(ControlTest, PluginStateRoundTripsThroughFile) {
		const TrackID track = rig.AddTrack("Bass");
		const DeviceID plugin = rig.AddPlugin(track, VST2("Synth"));
		const std::string file = Quote(rig.folder / "State.bin");
		Ask("device.saveState", std::format("{{\"device\": {}, \"path\": \"{}\"}}", plugin.value, file));
		EXPECT_NE(error, "");
		EXPECT_TRUE(Ask("app.info")["loading"].AsBool());
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["devices"].At(0)["state"].AsString(), "loading");
		rig.Settle();
		EXPECT_FALSE(Ask("app.info")["loading"].AsBool());
		EXPECT_EQ(Ask("project.get")["tracks"].At(0)["devices"].At(0)["state"].AsString(), "running");
		const JSONValue params = Ask("device.get", std::format("{{\"device\": {}}}", plugin.value))["parameters"];
		ASSERT_FALSE(params.Items().empty());
		const std::string name = params.At(0)["name"].AsString();
		const auto set = [&](f64 value) { Ask("device.set", std::format("{{\"device\": {}, \"values\": {{\"{}\": {}}}}}", plugin.value, name, value)); };
		set(0.75);
		EXPECT_EQ(error, "");
		rig.Settle();
		EXPECT_GT(Ask("device.saveState", std::format("{{\"device\": {}, \"path\": \"{}\"}}", plugin.value, file))["bytes"].AsInteger(), 0);
		set(0.25);
		rig.Settle();
		Ask("device.loadState", std::format("{{\"device\": {}, \"path\": \"{}\"}}", plugin.value, file));
		EXPECT_EQ(error, "");
		rig.Settle();
		EXPECT_NEAR(Ask("device.get", std::format("{{\"device\": {}}}", plugin.value))["parameters"].At(0)["value"].AsNumber(), 0.75, 1e-6);
	}

	TEST_F(ControlTest, RunsMenuCommands) {
		Ask("app.run", "{\"command\": \"add-track\"}");
		EXPECT_EQ(error, "commands need the app's window");
		std::vector<Command> ran;
		const auto canRun = [](Command command) { return command != Command::Undo; };
		const auto runNow = [&](Command command) {
			if (canRun(command))
				ran.push_back(command);
			return canRun(command);
		};
		ControlCommands app(rig.session, {canRun, runNow, [](Command command) { return command == Command::ToggleLoop; }});
		const auto run = [&](const char* id) { return *app.Answer(std::format("{{\"id\": 1, \"method\": \"app.run\", \"params\": {{\"command\": \"{}\"}}}}", id)); };
		EXPECT_NE(run("add-track").find("result"), std::string::npos);
		EXPECT_NE(run("undo").find("can't be used right now"), std::string::npos);
		EXPECT_NE(run("sing").find("no command"), std::string::npos);
		EXPECT_EQ(ran, std::vector<Command>{Command::AddTrack});
		JSONValue list;
		ASSERT_TRUE(JSONValue::Parse(*app.Answer("{\"id\": 1, \"method\": \"app.commands\"}"), list));
		EXPECT_EQ(list["result"].Items().size(), commands::GetAll().size());
		for (const JSONValue& command : list["result"].Items()) {
			EXPECT_EQ(command["enabled"].AsBool(), command["id"].AsString() != "undo");
			EXPECT_EQ(command["on"].AsBool(), command["id"].AsString() == "toggle-loop");
		}
	}

	namespace {
		class Client {
		public:
			using Answer = std::function<std::optional<std::string>(const std::string&)>;

			explicit Client(u16 port) : mSocket(Socket::Connect(port)) { connected = (bool)mSocket; }
			void Send(const std::string& text) { mSocket.Send(text); }
			std::string Read(ControlServer& server, usize lines, const Answer& answer) {
				std::string text;
				usize found = 0;
				std::vector<char> buffer(1 << 16);
				for (u32 idle = 0; idle < 200 && !closed && found < lines;) {
					server.Pump(answer);
					if (!mSocket.IsReadable(20)) {
						++idle;
						continue;
					}
					const i64 count = mSocket.Receive(buffer);
					closed = count <= 0;
					if (closed)
						break;
					text.append(buffer.data(), (usize)count);
					found += (usize)std::count(buffer.begin(), buffer.begin() + count, '\n');
				}
				return text;
			}

			bool connected = false;
			bool closed = false;
		private:
			Socket mSocket;
		};

		std::string Shout(const std::string& line) { return line == "{quiet}" ? "" : line + "!"; }
	}

	TEST(ControlServer, AnswersLines) {
		ControlServer server;
		ASSERT_TRUE(server.Start(0));
		EXPECT_TRUE(server.IsRunning());
		Client first(server.GetPort());
		Client second(server.GetPort());
		ASSERT_TRUE(first.connected && second.connected);
		first.Send("{one}\n{two}\r\n{quiet}\n{thr");
		first.Send("ee}\n");
		second.Send("{other}\n");
		EXPECT_EQ(first.Read(server, 3, Shout), "{one}!\n{two}!\n{three}!\n");
		EXPECT_EQ(second.Read(server, 1, Shout), "{other}!\n");
		EXPECT_EQ(server.GetClientCount(), 2u);
		server.Stop();
		EXPECT_FALSE(server.IsRunning());
		first.Read(server, 1, Shout);
		EXPECT_TRUE(first.closed);
	}

	TEST(ControlServer, SlowClientDoesntBlock) {
		constexpr usize kLines = 4;
		constexpr usize kSize = 4 << 20;
		ControlServer server;
		ASSERT_TRUE(server.Start(0));
		Client client(server.GetPort());
		client.Send("{a}\n{b}\n{c}\n{d}\n");
		usize heard = 0;
		const auto answer = [&](const std::string&) { return std::string(kSize, (char)('a' + heard++)); };
		const auto start = std::chrono::steady_clock::now();
		while (heard < kLines)
			server.Pump(answer);
		EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(1));
		const std::string text = client.Read(server, kLines, answer);
		ASSERT_EQ(text.size(), kLines * (kSize + 1));
		for (usize i = 0; i < kLines; ++i)
			EXPECT_EQ(text.substr(i * (kSize + 1), kSize), std::string(kSize, (char)('a' + i))) << i;
	}

	TEST(ControlServer, PumpHasTimeLimit) {
		ControlServer server;
		ASSERT_TRUE(server.Start(0));
		Client client(server.GetPort());
		std::string text;
		for (char name = 'a'; name <= 'z'; ++name)
			text += std::format("{{{}}}\n", name);
		client.Send(text);
		std::this_thread::sleep_for(std::chrono::milliseconds(200));
		std::string heard;
		const auto answer = [&](const std::string& line) {
			heard += line[1];
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			return "";
		};
		server.Pump(answer);
		EXPECT_LE(heard.size(), 2u);
		for (u32 i = 0; i < 1000 && heard.size() < 26; ++i)
			server.Pump(answer);
		EXPECT_EQ(heard, "abcdefghijklmnopqrstuvwxyz");
	}

	TEST(ControlServer, AsksAgainInOrder) {
		ControlServer server;
		ASSERT_TRUE(server.Start(0));
		Client client(server.GetPort());
		client.Send("{slow}\n{next}\n");
		u32 asked = 0;
		const auto answer = [&](const std::string& line) { return line == "{slow}" && ++asked < 3 ? std::nullopt : std::optional(line + "!"); };
		EXPECT_EQ(client.Read(server, 2, answer), "{slow}!\n{next}!\n");
		EXPECT_EQ(asked, 3u);
	}

	TEST(ControlServer, StopsImmediately) {
		ControlServer server;
		f64 seconds = 0.0;
		for (u32 i = 0; i < 20; ++i) {
			ASSERT_TRUE(server.Start(0));
			Client first(server.GetPort());
			Client second(server.GetPort());
			first.Send("{a}\n");
			second.Send("{b}\n");
			first.Read(server, 1, Shout);
			second.Read(server, 1, Shout);
			ASSERT_EQ(server.GetClientCount(), 2u);
			const auto start = std::chrono::steady_clock::now();
			server.Stop();
			seconds += std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count();
		}
		EXPECT_LT(seconds, 20 * 0.025);
	}

	TEST(ControlServer, DropsBrowserRequests) {
		ControlServer server;
		ASSERT_TRUE(server.Start(0));
		Client page(server.GetPort());
		u32 heard = 0;
		page.Send("POST / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n{\"id\": 1, \"method\": \"project.new\"}\n");
		page.Read(server, 1, [&](const std::string&) { ++heard; return "x"; });
		EXPECT_TRUE(page.closed);
		EXPECT_EQ(heard, 0u);
	}

	TEST(ControlServer, AcceptsNextClient) {
		ControlServer server;
		ASSERT_TRUE(server.Start(0));
		for (u32 i = 0; i < 40; ++i) {
			Client client(server.GetPort());
			ASSERT_TRUE(client.connected) << i;
			client.Send("{a}\n");
			ASSERT_EQ(client.Read(server, 1, Shout), "{a}!\n") << i;
		}
		u32 heard = 0;
		{
			Client client(server.GetPort());
			client.Send("{last}\n");
		}
		for (u32 i = 0; i < 1000 && heard == 0; ++i) {
			server.Pump([&](const std::string& line) { heard += line == "{last}"; return "x"; });
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		EXPECT_EQ(heard, 1u);
	}

	TEST(ControlServer, SecondServerCantUsePort) {
		ControlServer first;
		ASSERT_TRUE(first.Start(0));
		ControlServer second;
		const Status status = second.Start(first.GetPort());
		EXPECT_FALSE(status);
		EXPECT_FALSE(second.IsRunning());
		first.Stop();
		EXPECT_TRUE(second.Start(0));
	}
}
