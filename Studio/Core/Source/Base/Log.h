#pragma once

#include "Base/Types.h"

#include <format>
#include <functional>
#include <string_view>

namespace daw {
	enum class LogLevel : u8 {
		Info,
		Warning,
		Error
	};

	using LogSink = std::function<void(LogLevel, std::string_view)>;

	// set before other threads start
	void SetLogSink(LogSink sink);
	void Log(LogLevel level, std::string_view message);

	template <typename... Args>
	void LogInfo(std::format_string<Args...> format, Args&&... args) {
		Log(LogLevel::Info, std::format(format, std::forward<Args>(args)...));
	}

	template <typename... Args>
	void LogWarning(std::format_string<Args...> format, Args&&... args) {
		Log(LogLevel::Warning, std::format(format, std::forward<Args>(args)...));
	}

	template <typename... Args>
	void LogError(std::format_string<Args...> format, Args&&... args) {
		Log(LogLevel::Error, std::format(format, std::forward<Args>(args)...));
	}
}
