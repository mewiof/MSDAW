#pragma once

#include "Base/Background.h"
#include "Base/Types.h"

#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace daw {
	enum class FileKind : u8 {
		Folder,
		Audio,
		MIDI,
		Project
	};

	std::optional<FileKind> ClassifyFile(const std::filesystem::path& path);
	std::string GetAudioPattern();
	bool IsNameBefore(std::string_view a, std::string_view b);

	class FileBrowser {
	public:
		static constexpr usize kMaxFound = 500;

		struct Row {
			std::filesystem::path path;
			std::string name;
			FileKind kind = FileKind::Folder;
			u32 depth = 0;
			bool open = false;
			bool loading = false;
			bool missing = false;
			bool empty = false;
		};

		explicit FileBrowser(Background& background) : mBackground(background) {}
		~FileBrowser();
		FileBrowser(const FileBrowser&) = delete;
		FileBrowser& operator=(const FileBrowser&) = delete;

		const std::vector<std::filesystem::path>& GetRoots() const { return mRoots; }
		bool AddRoot(const std::filesystem::path& path);
		// can be missing (unplugged drive)
		void RestoreRoot(const std::filesystem::path& path);
		void RemoveRoot(const std::filesystem::path& path);
		bool IsRoot(const std::filesystem::path& path) const;

		const std::vector<Row>& GetRows();
		u32 GetRevision() const { return mRevision; }

		void SetOpen(const std::filesystem::path& path, bool open);
		void Refresh(const std::filesystem::path& path = {});

		void SetSearch(std::string text);
		const std::string& GetSearch() const { return mSearch; }
		bool IsSearching() const { return mSearching != nullptr; }
		bool IsCut() const { return mCut; }
	private:
		struct Entry {
			std::filesystem::path path;
			std::string name;
			FileKind kind = FileKind::Folder;
		};
		struct Folder {
			bool open = false;
			bool loading = false;
			bool missing = false;
			bool known = false;
			std::vector<Entry> entries;
			u32 request = 0;
		};
		struct Listing {
			std::vector<Entry> entries;
			bool missing = false;
			bool cut = false;
		};
		static Listing Read(const std::filesystem::path& path);
		static Listing Find(const std::vector<std::filesystem::path>& roots, const std::vector<std::string>& words, const std::atomic<bool>& cancel);
		void Load(const std::filesystem::path& path);
		void Describe(Row& row) const;
		void AddRows(const std::filesystem::path& path, u32 depth);
		void Change();
		void CancelSearch();
		void SearchAgain();

		Background& mBackground;
		std::vector<std::filesystem::path> mRoots;
		std::map<std::filesystem::path, Folder> mFolders;
		std::vector<Row> mRows;
		bool mStale = true;
		u32 mRevision = 0;
		std::string mSearch;
		std::shared_ptr<std::atomic<bool>> mSearching;
		std::vector<Entry> mFound;
		bool mCut = false;
		std::shared_ptr<bool> mAlive = std::make_shared<bool>(true);
	};
}
