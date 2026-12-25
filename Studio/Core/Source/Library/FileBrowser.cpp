#include "Library/FileBrowser.h"

#include "Base/File.h"
#include "Base/Text.h"

#include <algorithm>
#include <array>

namespace daw {
	static constexpr std::array<std::string_view, 8> kAudioExtensions = {".wav", ".flac", ".mp3", ".ogg", ".aif", ".aiff", ".aifc", ".wave"};

	std::optional<FileKind> ClassifyFile(const std::filesystem::path& path) {
		const std::string extension = Lower(PathText(path.extension()));
		if (std::ranges::find(kAudioExtensions, extension) != kAudioExtensions.end())
			return FileKind::Audio;
		if (extension == ".mid" || extension == ".midi")
			return FileKind::MIDI;
		if (extension == ".msdaw")
			return FileKind::Project;
		return std::nullopt;
	}

	std::string GetAudioPattern() {
		std::string pattern;
		for (const std::string_view extension : kAudioExtensions)
			pattern += (pattern.empty() ? "*" : ";*") + std::string(extension);
		return pattern;
	}

	bool IsNameBefore(std::string_view a, std::string_view b) {
		const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
		const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
		usize i = 0;
		usize j = 0;
		while (i < a.size() && j < b.size()) {
			if (isDigit(a[i]) && isDigit(b[j])) {
				while (i < a.size() && a[i] == '0')
					++i;
				while (j < b.size() && b[j] == '0')
					++j;
				const usize first = i;
				const usize second = j;
				while (i < a.size() && isDigit(a[i]))
					++i;
				while (j < b.size() && isDigit(b[j]))
					++j;
				if (i - first != j - second)
					return i - first < j - second;
				if (const int order = a.substr(first, i - first).compare(b.substr(second, j - second)); order != 0)
					return order < 0;
				continue;
			}
			const char x = fold(a[i++]);
			const char y = fold(b[j++]);
			if (x != y)
				return (u8)x < (u8)y;
		}
		return a.size() - i < b.size() - j;
	}

	FileBrowser::~FileBrowser() {
		CancelSearch();
	}

	void FileBrowser::Change() {
		mStale = true;
		++mRevision;
	}

	static std::string GetFolderKey(const std::filesystem::path& path) {
		std::string key = MakePathKey(PathText(path));
		while (key.size() > 1 && key.ends_with('/'))
			key.pop_back();
		return key;
	}

	bool FileBrowser::IsRoot(const std::filesystem::path& path) const {
		return std::ranges::find(mRoots, GetFolderKey(path), GetFolderKey) != mRoots.end();
	}

	bool FileBrowser::AddRoot(const std::filesystem::path& path) {
		std::error_code error;
		if (IsRoot(path) || !std::filesystem::is_directory(path, error))
			return false;
		RestoreRoot(path);
		return true;
	}

	void FileBrowser::RestoreRoot(const std::filesystem::path& path) {
		if (IsRoot(path))
			return;
		mRoots.push_back(path);
		Change();
	}

	void FileBrowser::RemoveRoot(const std::filesystem::path& path) {
		if (std::erase(mRoots, path) > 0)
			Change();
	}

	FileBrowser::Listing FileBrowser::Read(const std::filesystem::path& path) {
		Listing listing;
		std::error_code error;
		std::filesystem::directory_iterator iterator(path, std::filesystem::directory_options::skip_permission_denied, error);
		if (error) {
			listing.missing = true;
			return listing;
		}
		for (; !error && iterator != std::filesystem::directory_iterator(); iterator.increment(error)) {
			if (IsHidden(iterator->path()))
				continue;
			std::error_code type;
			const std::optional<FileKind> kind = iterator->is_directory(type) ? FileKind::Folder : ClassifyFile(iterator->path());
			if (kind)
				listing.entries.push_back({iterator->path(), PathText(iterator->path().filename()), *kind});
		}
		std::ranges::sort(listing.entries, [](const Entry& a, const Entry& b) {
			if ((a.kind == FileKind::Folder) != (b.kind == FileKind::Folder))
				return a.kind == FileKind::Folder;
			return IsNameBefore(a.name, b.name);
		});
		return listing;
	}

	void FileBrowser::Load(const std::filesystem::path& path) {
		Folder& folder = mFolders[path];
		folder.loading = true;
		const u32 request = ++folder.request;
		mBackground.Run([path] { return Read(path); },
						[this, alive = std::weak_ptr(mAlive), path, request](Listing listing) {
							if (alive.expired())
								return;
							Folder& answered = mFolders[path];
							if (answered.request != request)
								return;
							answered.loading = false;
							answered.known = true;
							answered.missing = listing.missing;
							answered.entries = std::move(listing.entries);
							Change();
						});
	}

	void FileBrowser::SetOpen(const std::filesystem::path& path, bool open) {
		Folder& folder = mFolders[path];
		if (folder.open == open)
			return;
		folder.open = open;
		if (open && !folder.loading)
			Load(path);
		Change();
	}

	void FileBrowser::Refresh(const std::filesystem::path& path) {
		for (auto& [name, folder] : mFolders) {
			if (std::mismatch(path.begin(), path.end(), name.begin(), name.end()).first != path.end())
				continue;
			if (folder.open)
				Load(name);
			else
				folder.known = false;
		}
		if (!mSearch.empty())
			SetSearch(std::exchange(mSearch, {}));
		Change();
	}

	void FileBrowser::Describe(Row& row) const {
		const auto found = mFolders.find(row.path);
		if (found == mFolders.end())
			return;
		const Folder& folder = found->second;
		row.open = folder.open;
		row.loading = folder.loading && !folder.known;
		row.missing = folder.missing;
		row.empty = folder.open && folder.known && !folder.missing && folder.entries.empty();
	}

	void FileBrowser::AddRows(const std::filesystem::path& path, u32 depth) {
		const auto found = mFolders.find(path);
		if (found == mFolders.end() || !found->second.open)
			return;
		for (const Entry& entry : found->second.entries) {
			Row row = {entry.path, entry.name, entry.kind, depth};
			if (entry.kind == FileKind::Folder)
				Describe(row);
			const bool open = row.open;
			mRows.push_back(std::move(row));
			if (open)
				AddRows(entry.path, depth + 1);
		}
	}

	const std::vector<FileBrowser::Row>& FileBrowser::GetRows() {
		if (!std::exchange(mStale, false))
			return mRows;
		mRows.clear();
		if (!mSearch.empty()) {
			for (const Entry& entry : mFound)
				mRows.push_back({entry.path, entry.name, entry.kind});
			return mRows;
		}
		for (const std::filesystem::path& root : mRoots) {
			Row row = {root, PathText(root.filename().empty() ? root : root.filename())};
			Describe(row);
			mRows.push_back(std::move(row));
			AddRows(root, 1);
		}
		return mRows;
	}

	FileBrowser::Listing FileBrowser::Find(const std::vector<std::filesystem::path>& roots, const std::vector<std::string>& words, const std::atomic<bool>& cancel) {
		Listing listing;
		for (const std::filesystem::path& root : roots) {
			std::error_code error;
			std::filesystem::recursive_directory_iterator iterator(root, std::filesystem::directory_options::skip_permission_denied, error);
			for (; !error && iterator != std::filesystem::recursive_directory_iterator(); iterator.increment(error)) {
				if (cancel.load(std::memory_order_relaxed))
					return listing;
				const std::optional<FileKind> kind = ClassifyFile(iterator->path());
				std::error_code type;
				if (!kind || iterator->is_directory(type))
					continue;
				const std::string name = PathText(iterator->path().filename());
				const std::string folded = Lower(name);
				if (!HasWords(folded, words))
					continue;
				if (listing.entries.size() == kMaxFound) {
					listing.cut = true;
					return listing;
				}
				listing.entries.push_back({iterator->path(), name, *kind});
			}
		}
		std::ranges::sort(listing.entries, [](const Entry& a, const Entry& b) { return IsNameBefore(a.name, b.name); });
		return listing;
	}

	void FileBrowser::CancelSearch() {
		if (mSearching)
			mSearching->store(true, std::memory_order_relaxed);
		mSearching = nullptr;
	}

	void FileBrowser::SetSearch(std::string text) {
		text = std::string(Trim(text));
		if (text == mSearch)
			return;
		CancelSearch();
		mSearch = std::move(text);
		mFound.clear();
		mCut = false;
		Change();
		if (mSearch.empty())
			return;
		mSearching = std::make_shared<std::atomic<bool>>(false);
		mBackground.Run([roots = mRoots, words = SplitWords(mSearch), cancel = mSearching] { return Find(roots, words, *cancel); },
						[this, alive = std::weak_ptr(mAlive), search = std::weak_ptr(mSearching)](Listing listing) {
							if (alive.expired() || search.lock() != mSearching || !mSearching)
								return;
							mSearching = nullptr;
							mFound = std::move(listing.entries);
							mCut = listing.cut;
							Change();
						});
	}
}
