#pragma once

#include "Base/JSON.h"
#include "Screen/Commands.h"
#include "Session/Session.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace daw {
	class ControlCommands {
	public:
		struct Hooks {
			std::function<bool(Command)> canRun;
			// false = can't run now
			std::function<bool(Command)> run;
			std::function<bool(Command)> isOn;
		};
		explicit ControlCommands(Session& session, Hooks hooks = {}) : mSession(session), mHooks(std::move(hooks)) {}

		// nullopt = ask again later (with the same message)
		std::optional<std::string> Answer(const std::string& message);

		struct Argument {
			const char* name = "";
			const char* type = "";
			const char* description = "";
			bool required = false;
			std::vector<Argument> fields = {};
		};
		struct Call;
		struct Method {
			// never rename (used by scripts)
			const char* name = "";
			const char* description = "";
			std::vector<Argument> arguments;
			Status (*run)(Call& call);
		};
		static const std::vector<Method>& GetMethods();
	private:
		Session& mSession;
		Hooks mHooks;
		bool mAgain = false;
	};
}
