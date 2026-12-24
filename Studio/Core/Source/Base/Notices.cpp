#include "Base/Notices.h"

#include "Base/Text.h"
#include "Base/Types.h"

#include <algorithm>

namespace daw {
	namespace {
		std::vector<std::string_view> SplitLines(std::string_view text) {
			std::vector<std::string_view> lines;
			while (!text.empty()) {
				const usize end = std::min(text.find('\n'), text.size());
				std::string_view line = text.substr(0, end);
				if (line.ends_with('\r'))
					line.remove_suffix(1);
				lines.push_back(line);
				text.remove_prefix(std::min(end + 1, text.size()));
			}
			return lines;
		}

		bool IsRule(std::string_view line) {
			return line.size() >= 40 && line.find_first_not_of('=') == std::string_view::npos;
		}

		std::string_view GetTitle(std::string_view line) {
			const usize digits = std::min(line.find_first_not_of("0123456789"), line.size());
			return digits > 0 && line.substr(digits).starts_with(". ") ? line.substr(digits + 2) : std::string_view();
		}

		std::string TakeField(const std::vector<std::string_view>& lines, usize& at, std::string_view label) {
			if (at >= lines.size() || !lines[at].starts_with(label))
				return {};
			std::string text(Trim(lines[at].substr(label.size())));
			for (++at; at < lines.size() && lines[at].starts_with(' '); ++at)
				text += " " + std::string(Trim(lines[at]));
			while (at < lines.size() && Trim(lines[at]).empty())
				++at;
			return text;
		}
	}

	std::vector<Notice> SplitNotices(std::string_view file) {
		const std::vector<std::string_view> lines = SplitLines(file);
		const auto isHead = [&](usize i) { return i + 2 < lines.size() && IsRule(lines[i]) && !GetTitle(lines[i + 1]).empty() && IsRule(lines[i + 2]); };
		std::vector<Notice> notices;
		for (usize i = 0; i < lines.size();) {
			if (!isHead(i)) {
				++i;
				continue;
			}
			Notice& notice = notices.emplace_back();
			const std::string_view title = GetTitle(lines[i + 1]);
			const usize arrow = title.find(" -> ");
			notice.name = Trim(title.substr(0, arrow));
			if (arrow != std::string_view::npos)
				notice.version = Trim(title.substr(arrow + 4));
			i += 3;
			while (i < lines.size() && Trim(lines[i]).empty())
				++i;
			notice.license = TakeField(lines, i, "License:");
			notice.role = TakeField(lines, i, "Where:");
			for (; i < lines.size() && !isHead(i); ++i)
				notice.text += std::string(lines[i]) + "\n";
			while (notice.text.ends_with('\n'))
				notice.text.pop_back();
		}
		return notices;
	}
}
