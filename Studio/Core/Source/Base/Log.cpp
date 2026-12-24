#include "Base/Log.h"

#include <utility>

namespace daw {
	static LogSink& Sink() {
		static LogSink sink;
		return sink;
	}

	void SetLogSink(LogSink sink) {
		Sink() = std::move(sink);
	}

	void Log(LogLevel level, std::string_view message) {
		if (Sink())
			Sink()(level, message);
	}
}
