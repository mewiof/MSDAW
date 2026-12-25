#include "Console/Console.h"

#include "Base/Log.h"
#include "Console/Commands.h"

#include <cstdio>

namespace daw::console {
	namespace {
		struct Command {
			std::string_view name;
			const char* usage;
			const char* about;
			usize needed;
			int (*run)(Arguments arguments);
		};

		constexpr Command kCommands[] = {
			{"--render", "<project> <out.wav> [startBeat endBeat]", "renders a project (or a range) to a 16-bit WAV file", 2, Render},
			{"--serve", "", "renders 1 project repeatedly, reads commands from stdin", 0, Serve},
			{"--params", "<plugin> [classId|-] [state.bin]", "lists parameters (index, name, value, display text)", 1, ListParams},
			{"--sweep", "<plugin> <classId|-> <index> <steps>", "lists display texts over a parameter's range", 4, Sweep},
			{"--state", "<plugin> <classId|-> <out.bin>", "writes the state of a new instance", 3, WriteState},
			{"--classes", "<plugin>", "lists plugins in a file", 1, ListClasses},
			{"--probe", "<plugin> <classId|-> <state.bin|-> <out.wav> <stateFirst 0|1> <note>", "renders 1 note of a plugin", 6, Probe},
			{"--bake", "<plugin> <classId|-> <state.bin|-> <params.txt> <out.bin>", "writes the state with changed parameters (params.txt: index + value per line)", 5, Bake},
			{"--scan-worker", "<plugin> <result.json>", "scans 1 plugin (used by the app)", 2, ScanWorker}};
	}

	int Run(const std::vector<std::string>& arguments) {
		SetLogSink([](LogLevel level, std::string_view message) {
			if (level != LogLevel::Info)
				std::fprintf(stderr, "%.*s\n", (int)message.size(), message.data());
		});
		const Command* command = nullptr;
		for (const Command& entry : kCommands) {
			if (!arguments.empty() && entry.name == arguments[0])
				command = &entry;
		}
		if (!command) {
			std::printf("MSDAWConsole <command>\n");
			for (const Command& entry : kCommands)
				std::printf("  %s %s\n      %s\n", entry.name.data(), entry.usage, entry.about);
			return arguments.empty() || arguments[0] == "--help" ? 0 : kWrongUsage;
		}
		const Arguments rest = Arguments(arguments).subspan(1);
		const int code = rest.size() < command->needed ? kWrongUsage : command->run(rest);
		if (code == kWrongUsage)
			std::printf("usage: %s %s\n", command->name.data(), command->usage);
		return code;
	}
}
