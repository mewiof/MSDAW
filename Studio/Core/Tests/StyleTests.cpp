#include "Base/File.h"
#include "Base/Text.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

namespace daw::test {
	namespace {
		const std::filesystem::path kStudio = MSDAW_TEST_STUDIO;

		struct SourceFile {
			std::string name;
			std::string text;

			bool IsCode() const { return name.ends_with(".h") || name.ends_with(".cpp"); }
			std::vector<std::string_view> GetLines() const {
				std::vector<std::string_view> lines;
				std::string_view rest = text;
				while (!rest.empty()) {
					const usize end = std::min(rest.find('\n'), rest.size());
					lines.push_back(rest.substr(0, end));
					rest.remove_prefix(std::min(end + 1, rest.size()));
				}
				return lines;
			}
		};

		const std::vector<SourceFile>& GetFiles() {
			static const std::vector<SourceFile> kFiles = [] {
				std::vector<SourceFile> files;
				const auto add = [&](const std::filesystem::path& path) {
					SourceFile file;
					file.name = ToUTF8(path.lexically_relative(kStudio).generic_u16string());
					EXPECT_TRUE(ReadFile(path, file.text)) << file.name;
					files.push_back(std::move(file));
				};
				for (const char* folder : {"Source", "Core/Source", "Core/Tests", "Core/Tools", "Assets/UI", "CMake", "Docs", "Tools"}) {
					if (!std::filesystem::is_directory(kStudio / folder))
						continue;
					for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(kStudio / folder)) {
						static const std::set<std::string> kKinds = {".h", ".cpp", ".slss", ".slxml", ".cmake", ".md", ".mjs"};
						if (entry.is_regular_file() && kKinds.contains(PathText(entry.path().extension())) && PathText(entry.path()).find("node_modules") == std::string::npos)
							add(entry.path());
					}
				}
				add(kStudio / "CMakeLists.txt");
				add(kStudio / "Core/CMakeLists.txt");
				return files;
			}();
			return kFiles;
		}

		const std::string& GetFile(std::string_view name) {
			static const std::string kNone;
			const auto found = std::ranges::find(GetFiles(), name, &SourceFile::name);
			EXPECT_NE(found, GetFiles().end()) << name;
			return found != GetFiles().end() ? found->text : kNone;
		}

		std::optional<std::string_view> FindComment(std::string_view line) {
			char quote = 0;
			for (usize i = 0; i + 1 < line.size(); ++i) {
				if (quote) {
					if (line[i] == '\\')
						++i;
					else if (line[i] == quote)
						quote = 0;
				} else if (line[i] == '"' || (line[i] == '\'' && (i == 0 || !std::isalnum((u8)line[i - 1])))) {
					quote = line[i];
				} else if (line[i] == '/' && line[i + 1] == '/') {
					return line.substr(i + 2);
				}
			}
			return std::nullopt;
		}
	}

	TEST(Style, FilesAreClean) {
		ASSERT_GT(GetFiles().size(), 300u);
		for (const SourceFile& file : GetFiles()) {
			EXPECT_EQ(file.text.find('\r'), std::string::npos) << file.name << " has CRLF line endings";
			EXPECT_TRUE(file.text.ends_with('\n') && !file.text.ends_with("\n\n")) << file.name << " must end with 1 newline";
			EXPECT_EQ(file.text.find("\xE2\x80\x94"), std::string::npos) << file.name << " has an em dash";
			const std::vector<std::string_view> lines = file.GetLines();
			bool raw = false;
			for (usize i = 0; i < lines.size(); ++i) {
				const std::string_view line = lines[i];
				const bool inside = raw;
				if (line.find("R\"") != std::string_view::npos)
					raw = true;
				if (raw && line.find(")\"") != std::string_view::npos)
					raw = false;
				if (inside || file.name.ends_with(".md"))
					continue;
				EXPECT_FALSE(line.ends_with(' ') || line.ends_with('\t')) << file.name << ":" << i + 1 << " has trailing whitespace";
				EXPECT_FALSE(line.starts_with(' ')) << file.name << ":" << i + 1 << " must be indented with tabs";
			}
		}
	}

	TEST(Style, CommentStyle) {
		static const std::set<std::string, std::less<>> kNames = {"Linux", "Windows"};
		for (const SourceFile& file : GetFiles()) {
			if (!file.IsCode())
				continue;
			const std::vector<std::string_view> lines = file.GetLines();
			bool first = true;
			for (usize i = 0; i < lines.size(); ++i) {
				const std::optional<std::string_view> found = FindComment(lines[i]);
				if (!found || Trim(*found).empty()) {
					first = true;
					continue;
				}
				const std::string_view comment = Trim(*found);
				const std::string where = file.name + ":" + std::to_string(i + 1);
				EXPECT_FALSE(comment.starts_with("==") || comment.starts_with("--")) << where << " is a divider";
				const bool trailing = Trim(lines[i].substr(0, lines[i].size() - found->size() - 2)).size() > 0;
				if (first || trailing) {
					const std::string_view word = comment.substr(0, comment.find_first_of(" ,.:;()"));
					const bool capital = std::isupper((u8)word.front());
					const bool plain = capital && std::ranges::none_of(word.substr(1), [](char c) { return std::isupper((u8)c) || std::isdigit((u8)c); });
					EXPECT_FALSE(plain && !kNames.contains(word)) << where << " starts with a capital: " << comment;
				}
				first = trailing;
				const bool more = i + 1 < lines.size() && Trim(lines[i + 1]).starts_with("//");
				if (!more)
					EXPECT_FALSE(comment.ends_with('.') && !comment.ends_with("...")) << where << " ends with a period: " << comment;
			}
			EXPECT_FALSE(std::regex_search(file.text, std::regex("\\n\\s*/\\*[^\\n]*[^\\\\\\n]\\n"))) << file.name << " has a block comment";
		}
	}

	TEST(Style, SystemHeadersStayInPlatformFolders) {
		const std::regex pattern("#include <(windows|winsock2|shlobj|psapi|unistd|fcntl|poll|dlfcn|spawn|pthread|sys/[a-z]+|linux/[a-z]+|sound/[a-z]+|netinet/[a-z]+|X11/[A-Za-z]+)\\.h>");
		usize found = 0;
		for (const SourceFile& file : GetFiles()) {
			if (!file.name.starts_with("Core/Source/") && !file.name.starts_with("Source/"))
				continue;
			const bool uses = std::regex_search(file.text, pattern);
			found += uses;
			EXPECT_FALSE(uses && file.name.find("/Platform/") == std::string::npos) << file.name;
		}
		EXPECT_GT(found, 0u);
	}

	TEST(Style, FolderDependencies) {
		static const std::map<std::string, std::set<std::string>> kCore = {
			{"Base", {}},
			{"Time", {"Base", "Model"}},
			{"Model", {"Base", "Time"}},
			{"DSP", {"Base"}},
			{"Media", {"Base", "DSP"}},
			{"Library", {"Base"}},
			{"Devices", {"Base", "DSP", "Model", "Time"}},
			{"Input", {"Base", "Devices"}},
			{"Edit", {"Base", "Devices", "Model", "Time"}},
			{"Format", {"Base", "Devices", "Edit", "Model", "Time"}},
			{"Host", {"Base", "Devices", "Model"}},
			{"Engine", {"Base", "DSP", "Devices", "Media", "Model", "Time"}},
			{"Session", {"Base", "DSP", "Devices", "Edit", "Engine", "Format", "Host", "Input", "Library", "Media", "Model", "Time"}},
			{"Screen", {"Base", "Edit", "Model", "Session", "Time"}},
			{"Control", {"Base", "Devices", "Edit", "Model", "Screen", "Session"}},
			{"Console", {"Base", "Edit", "Format", "Host", "Media", "Session"}},
		};
		static const std::vector<std::string> kStudioOrder = {"Kit", "Audio", "App", "Views", "Cards", "Windows", "Shell"};
		const std::regex pattern("#include \"([A-Za-z0-9]+)/");
		for (const SourceFile& file : GetFiles()) {
			const bool core = file.name.starts_with("Core/Source/");
			const bool studio = file.name.starts_with("Source/") && std::ranges::count(file.name, '/') > 1;
			if (!core && !studio)
				continue;
			const usize start = core ? 12 : 7;
			const std::string folder = file.name.substr(start, file.name.find('/', start) - start);
			if (core)
				ASSERT_TRUE(kCore.contains(folder)) << folder;
			else
				ASSERT_NE(std::ranges::find(kStudioOrder, folder), kStudioOrder.end()) << folder;
			for (std::sregex_iterator it(file.text.begin(), file.text.end(), pattern), end; it != end; ++it) {
				const std::string other = (*it)[1];
				if (core) {
					EXPECT_NE(other, "Shalltear") << file.name;
					EXPECT_TRUE(other == folder || !kCore.contains(other) || kCore.at(folder).contains(other)) << file.name << " includes " << other;
					EXPECT_EQ(std::ranges::find(kStudioOrder, other), kStudioOrder.end()) << file.name << " includes " << other;
				} else if (const auto theirs = std::ranges::find(kStudioOrder, other); theirs != kStudioOrder.end()) {
					EXPECT_LE(theirs - kStudioOrder.begin(), std::ranges::find(kStudioOrder, folder) - kStudioOrder.begin()) << file.name << " includes " << other;
				}
			}
			if (core)
				EXPECT_EQ(file.text.find("Shalltear.h"), std::string::npos) << file.name;
		}
	}

	TEST(Style, ColorsAndTextSizesAreTokens) {
		const std::regex code("\"#[0-9a-fA-F]{3,8}\"|FromHex\\(|Paint\\(\\s*[0-9.]|\\.size = [0-9]+(\\.[0-9]+)?f?, \\.paint");
		for (const SourceFile& file : GetFiles()) {
			if (!file.name.starts_with("Source/") || file.name == "Source/Kit/Theme.h" || !file.IsCode())
				continue;
			const std::vector<std::string_view> lines = file.GetLines();
			for (usize i = 0; i < lines.size(); ++i)
				EXPECT_FALSE(std::regex_search(lines[i].begin(), lines[i].end(), code)) << file.name << ":" << i + 1 << " " << lines[i];
		}
		const std::string& sheet = GetFile("Assets/UI/Studio.slss");
		EXPECT_FALSE(std::regex_search(sheet, std::regex("#[0-9a-fA-F]{3,8}\\b|rgba?\\(|font-size: [0-9]")));
	}

	TEST(Style, SheetUsesKnownClassesAndTokens) {
		const std::string sheet = std::regex_replace(GetFile("Assets/UI/Studio.slss"), std::regex("/\\*[^*]*\\*/"), "");
		const std::string& theme = GetFile("Source/Kit/Theme.h");
		std::string sources;
		for (const SourceFile& file : GetFiles()) {
			if (file.name.starts_with("Source/") || file.name.ends_with(".slxml"))
				sources += file.text;
		}
		std::set<std::string> words;
		const std::regex literal("\"([a-z][a-z0-9 -]*)\"");
		for (std::sregex_iterator it(sources.begin(), sources.end(), literal), end; it != end; ++it) {
			const std::string text = (*it)[1];
			for (usize at = 0; at < text.size();) {
				const usize stop = std::min(text.find(' ', at), text.size());
				words.insert(text.substr(at, stop - at));
				at = stop + 1;
			}
		}

		std::set<std::string> selectors;
		std::set<std::string> classes;
		const std::regex rule("([^{}]+)\\{");
		const std::regex simple("\\.([a-z0-9-]+)(:[a-z]+)?");
		for (std::sregex_iterator it(sheet.begin(), sheet.end(), rule), end; it != end; ++it) {
			const std::string selector(Trim((*it)[1].str()));
			EXPECT_TRUE(selectors.insert(selector).second) << selector << " is defined twice";
			if (selector.find(".slt-") != std::string::npos)
				continue;
			std::smatch match;
			ASSERT_TRUE(std::regex_match(selector, match, simple)) << selector;
			classes.insert(match[1]);
			EXPECT_TRUE(words.contains(match[1])) << "unused class " << match[1];
		}
		for (std::sregex_iterator it(sources.begin(), sources.end(), literal), end; it != end; ++it) {
			const std::string text = (*it)[1];
			std::vector<std::string> names;
			for (usize at = 0; at < text.size();) {
				const usize stop = std::min(text.find(' ', at), text.size());
				names.push_back(text.substr(at, stop - at));
				at = stop + 1;
			}
			if (names.size() < 2 || !classes.contains(names.front()))
				continue;
			EXPECT_LE(names.size(), 4u) << text << " has > 4 classes";
			for (const std::string& name : names)
				EXPECT_TRUE(classes.contains(name)) << name << " of \"" << text << "\" isn't in the sheet";
		}
		const std::regex token("var\\(--daw-([a-z0-9-]+)\\)");
		for (std::sregex_iterator it(sheet.begin(), sheet.end(), token), end; it != end; ++it)
			EXPECT_NE(theme.find("\"" + (*it)[1].str() + "\""), std::string::npos) << (*it)[1] << " isn't in the theme";
	}
}
