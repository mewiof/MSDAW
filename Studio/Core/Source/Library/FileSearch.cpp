#include "Library/FileSearch.h"

#include "Base/Text.h"
#include "Library/FolderWalk.h"

#include <map>
#include <system_error>
#include <unordered_map>

namespace daw {
	namespace {
		u32 CountCommonEnd(const std::filesystem::path& a, const std::filesystem::path& b) {
			u32 count = 0;
			auto x = a.end();
			auto y = b.end();
			while (x != a.begin() && y != b.begin()) {
				--x;
				--y;
				if (!EqualsNoCase(PathText(*x), PathText(*y)))
					break;
				++count;
			}
			return count;
		}
	}

	std::vector<MovedFile> FindMovedFiles(const std::filesystem::path& folder, const std::vector<std::string>& missing, const std::atomic<bool>* cancel) {
		struct Best {
			std::filesystem::path path;
			u32 score = 0;
		};
		std::unordered_multimap<std::string, usize> wanted;
		for (usize i = 0; i < missing.size(); ++i)
			wanted.emplace(Lower(PathText(TextPath(missing[i]).filename())), i);
		std::vector<Best> best(missing.size());

		WalkFolder(folder, [&](const std::filesystem::directory_entry& entry, bool) {
			if (cancel && cancel->load(std::memory_order_relaxed))
				return Walk::Stop;
			const auto [first, last] = wanted.equal_range(Lower(PathText(entry.path().filename())));
			std::error_code failed;
			if (first == last || !entry.is_regular_file(failed))
				return Walk::Enter;
			for (auto name = first; name != last; ++name) {
				const u32 score = CountCommonEnd(TextPath(missing[name->second]), entry.path());
				if (score > best[name->second].score)
					best[name->second] = {entry.path(), score};
			}
			return Walk::Enter;
		});

		std::vector<MovedFile> found;
		for (usize i = 0; i < missing.size(); ++i) {
			if (best[i].score > 0)
				found.push_back({missing[i], best[i].path});
		}
		return found;
	}

	std::vector<MovedFile> FollowMovedFile(const MovedFile& known, const std::vector<std::string>& missing) {
		const std::filesystem::path from = TextPath(known.from);
		std::filesystem::path before = from.parent_path();
		std::filesystem::path after = known.to.parent_path();
		const u32 common = CountCommonEnd(before, after);
		for (u32 i = 0; i < common; ++i) {
			before = before.parent_path();
			after = after.parent_path();
		}

		std::vector<MovedFile> found;
		for (const std::string& file : missing) {
			if (file == known.from)
				continue;
			const std::filesystem::path path = TextPath(file);
			const std::filesystem::path inside = path.lexically_relative(before);
			std::error_code error;
			if (const std::filesystem::path moved = after / inside; !inside.empty() && *inside.begin() != ".." && std::filesystem::is_regular_file(moved, error))
				found.push_back({file, moved});
			else if (const std::filesystem::path sibling = known.to.parent_path() / path.filename(); std::filesystem::is_regular_file(sibling, error))
				found.push_back({file, sibling});
		}
		return found;
	}
}
