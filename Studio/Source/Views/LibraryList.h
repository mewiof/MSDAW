#pragma once

#include "App/View.h"
#include "Kit/ListView.h"
#include "Library/FileBrowser.h"
#include "Views/TrackDrop.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace daw {
	class LibraryList : public ListView, protected View {
	public:
		LibraryList(Studio& studio, ElementHandle parent) : ListView(studio.GetKit(), parent), View(studio) {}

		virtual void Update() = 0;
		virtual void SetSearch(const std::string& text) = 0;
		usize GetCount() const { return GetRowCount(); }

		std::optional<usize> GetChosen() const { return mChosen; }
		void Choose(std::optional<usize> row);
		bool Move(i32 rows);
		virtual void Open(usize row) = 0;
		virtual void Unfold(usize, bool) {}

		std::function<void(LibraryList&)> onChoose;
	protected:
		virtual void OnMoved(usize) {}
		void OnRowPress(usize row, Vec2 at) override;
		void OnRowDoubleClick(usize row) override { Open(row); }

		struct Face {
			Icon icon = Icon::None;
			std::string_view text = {};
			std::string_view tag = {};
			f32 indent = 0.0f;
			Paint paint = theme::kText;
			Paint iconPaint = theme::kTextMuted;
		};
		void DrawFace(Painter& painter, usize row, const ui::Rect& area, bool hovered, const Face& face);
		void OpenDeviceMenu(std::function<Ref<Device>()> make, std::vector<ui::Widgets::MenuItem> more = {});

		TrackDrop mDrops{mStudio};
		std::optional<usize> mChosen;
	};

	class DeviceList final : public LibraryList {
	public:
		DeviceList(Studio& studio, ElementHandle parent);

		void Update() override {}
		void SetSearch(const std::string& text) override;
		void Open(usize row) override;
	protected:
		usize GetRowCount() const override { return mRows.size(); }
		void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
		std::string GetHint() const override { return "No matches"; }
		void OnRowDrag(usize row) override;
		void OnMenu(std::optional<usize> row) override;
	private:
		std::vector<usize> mRows;
	};

	class PluginList final : public LibraryList {
	public:
		using LibraryList::LibraryList;

		void Update() override;
		void SetSearch(const std::string& text) override;
		void Open(usize row) override;
	protected:
		usize GetRowCount() const override { return mRows.size(); }
		void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
		std::string GetHint() const override;
		void OnRowDrag(usize row) override;
		void OnMenu(std::optional<usize> row) override;
	private:
		const PluginInfo& GetPlugin(usize row) const { return mSession.GetCatalog().GetPlugins()[mRows[row]]; }
		void Fill();

		std::vector<std::string> mWords;
		std::vector<usize> mRows;
		u32 mRevision = 0;
	};

	class FileList final : public LibraryList {
	public:
		FileList(Studio& studio, ElementHandle parent);

		void Update() override;
		void SetSearch(const std::string& text) override { mBrowser.SetSearch(text); }
		void Open(usize row) override;
		void Unfold(usize row, bool open) override;

		void AddFolder();
		bool IsCut() const { return mBrowser.IsCut(); }
	protected:
		usize GetRowCount() const override { return mRows.size(); }
		void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
		std::string GetHint() const override;
		void OnMoved(usize row) override;
		void OnRowPress(usize row, Vec2 at) override;
		void OnRowClick(usize row, Vec2 at) override;
		void OnRowDrag(usize row) override;
		void OnMenu(std::optional<usize> row) override;
		bool OnDragOver(Vec2 at) override;
		void OnDrop(Vec2 at) override;
	private:
		bool IsPicked(const FileBrowser::Row& row) const { return std::ranges::find(mPicked, row.path) != mPicked.end(); }
		std::vector<std::filesystem::path> GetPicked(usize row) const;
		void Import(std::vector<std::filesystem::path> files);
		void AddRoot(const std::filesystem::path& path);
		void SaveRoots();
		void TogglePreview(const std::filesystem::path& file);

		FileBrowser mBrowser{mSession.GetBackground()};
		std::vector<FileBrowser::Row> mRows;
		u32 mRevision = (u32)-1;
		std::vector<std::filesystem::path> mPicked;
		FileDialog mDialog;
	};
}
