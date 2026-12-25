#include "Views/LibraryList.h"

#include "App/Explorer.h"
#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Kit/FileDialog.h"

#include <algorithm>
#include <format>

namespace daw {
	void LibraryList::Choose(std::optional<usize> row) {
		mChosen = row;
		if (!row)
			return;
		Reveal(*row);
		if (onChoose)
			onChoose(*this);
	}

	bool LibraryList::Move(i32 rows) {
		const i64 row = mChosen ? (i64)*mChosen + rows : rows > 0 ? 0 : (i64)GetRowCount() - 1;
		if (row < 0 || row >= (i64)GetRowCount())
			return false;
		Choose((usize)row);
		OnMoved((usize)row);
		return true;
	}

	void LibraryList::OnRowPress(usize row, Vec2) {
		mWorkspace.area = Area::Library;
		Choose(row);
	}

	void LibraryList::DrawFace(Painter& painter, usize row, const ui::Rect& area, bool hovered, const Face& face) {
		if (hovered || row == mChosen)
			painter.Fill(area, row == mChosen ? theme::kHover : theme::kRaised);
		const f32 left = area.x + 8.0f + face.indent;
		painter.Icon(face.icon, left + 6.0f, area.y + area.h / 2.0f, 13.0f, face.iconPaint);
		f32 right = area.x + area.w - 8.0f;
		if (!face.tag.empty()) {
			const TextLook tag = {.size = theme::kFontCaption, .paint = theme::kTextDim};
			const f32 width = std::min(painter.Measure(face.tag, tag).x, (right - left) * 0.5f);
			painter.Text({right - width, area.y, width, area.h}, face.tag, tag);
			right -= width + 6.0f;
		}
		painter.Text({left + 18.0f, area.y, right - left - 18.0f, area.h}, face.text, {.paint = face.paint});
	}

	void LibraryList::OpenDeviceMenu(std::function<Ref<Device>()> make, std::vector<ui::Widgets::MenuItem> more) {
		const Track* track = find::TrackByID(mDocument.Get(), mWorkspace.GetTrack(mDocument.Get()));
		std::vector<ui::Widgets::MenuItem> items(2);
		items[0].label = std::format("Add to {}", track->name);
		items[0].onSelect = [this, make, id = track->id] { mDrops.Add(make(), {id}); };
		items[1].label = "Add on New Track";
		items[1].onSelect = [this, make] { mDrops.Add(make(), {}); };
		items.insert(items.end(), more.begin(), more.end());
		mStudio.OpenMenu(View::mLife, std::move(items));
	}

	DeviceList::DeviceList(Studio& studio, ElementHandle parent) : LibraryList(studio, parent) {
		SetSearch({});
	}

	void DeviceList::SetSearch(const std::string& text) {
		const std::vector<std::string> words = SplitWords(text);
		mRows.clear();
		mChosen.reset();
		const std::vector<DeviceType>& types = GetDeviceTypes();
		for (usize i = 0; i < types.size(); ++i) {
			if (HasWords(Lower(types[i].title), words))
				mRows.push_back(i);
		}
	}

	void DeviceList::Open(usize row) {
		if (row >= mRows.size())
			return;
		const Ref<Device> device = MakeDevice(GetDeviceTypes()[mRows[row]].id);
		mDrops.Add(device, mWorkspace.FindSlot(mDocument.Get(), *device));
	}

	void DeviceList::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) {
		const DeviceType& type = GetDeviceTypes()[mRows[row]];
		if (hovered)
			SetHint(type.description);
		DrawFace(painter, row, area, hovered, {.icon = type.id == "Rack" ? Icon::Rack : type.id == "Modulator" ? Icon::Knob : Icon::Device, .text = type.title});
	}

	void DeviceList::OnRowDrag(usize row) {
		const DeviceType& type = GetDeviceTypes()[mRows[row]];
		mStudio.StartDrag({.device = MakeDevice(type.id)}, type.title);
	}

	void DeviceList::OnMenu(std::optional<usize> row) {
		if (!row)
			return;
		Choose(row);
		OpenDeviceMenu([id = GetDeviceTypes()[mRows[*row]].id] { return MakeDevice(id); });
	}

	void PluginList::Fill() {
		mRevision = mSession.GetCatalog().GetRevision();
		mRows.clear();
		mChosen.reset();
		const std::vector<PluginInfo>& plugins = mSession.GetCatalog().GetPlugins();
		for (usize i = 0; i < plugins.size(); ++i) {
			if (HasWords(Lower(std::format("{} {}", plugins[i].ref.name, plugins[i].vendor)), mWords))
				mRows.push_back(i);
		}
	}

	void PluginList::Update() {
		if (mSession.GetCatalog().GetRevision() != mRevision)
			Fill();
	}

	void PluginList::SetSearch(const std::string& text) {
		mWords = SplitWords(text);
		Fill();
	}

	void PluginList::Open(usize row) {
		if (row >= mRows.size())
			return;
		const Ref<Device> device = MakePluginDevice(GetPlugin(row).ref);
		mDrops.Add(device, mWorkspace.FindSlot(mDocument.Get(), *device));
	}

	std::string PluginList::GetHint() const {
		return mSession.GetCatalog().GetPlugins().empty() ? mSession.GetScanner().IsRunning() ? "Scanning..." : "No plugins yet" : "No matches";
	}

	void PluginList::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) {
		const PluginInfo& plugin = GetPlugin(row);
		if (hovered)
			SetHint(plugin.vendor.empty() ? plugin.ref.path : std::format("{}\n{}", plugin.vendor, plugin.ref.path));
		DrawFace(painter, row, area, hovered, {.icon = plugin.ref.instrument ? Icon::Keyboard : Icon::Plug, .text = plugin.ref.name, .tag = plugin.ref.format == PluginFormat::VST2 ? "VST2" : "VST3"});
	}

	void PluginList::OnRowDrag(usize row) {
		const PluginRef& ref = GetPlugin(row).ref;
		mStudio.StartDrag({.device = MakePluginDevice(ref)}, ref.name);
	}

	void PluginList::OnMenu(std::optional<usize> row) {
		if (!row)
			return;
		Choose(row);
		const PluginRef ref = GetPlugin(*row).ref;
		ui::Widgets::MenuItem show;
		show.label = std::format("Show in {}", GetExplorerName());
		show.separatorBefore = true;
		show.onSelect = [path = TextPath(ref.path)] { ShowInExplorer(path); };
		OpenDeviceMenu([ref] { return MakePluginDevice(ref); }, {std::move(show)});
	}

	FileList::FileList(Studio& studio, ElementHandle parent) : LibraryList(studio, parent) {
		TakeDrops();
		for (const std::string& folder : mPreferences.libraryFolders) {
			mBrowser.RestoreRoot(TextPath(folder));
			mBrowser.SetOpen(TextPath(folder), true);
		}
	}

	void FileList::Update() {
		mStudio.Report(mDialog.Update());
		if (const std::string error = mSession.GetPreview().TakeError(); !error.empty())
			mStudio.Report(Status::Error(error));
		if (mBrowser.GetRevision() == mRevision)
			return;
		mRevision = mBrowser.GetRevision();
		const std::filesystem::path chosen = mChosen ? mRows[*mChosen].path : std::filesystem::path();
		mRows = mBrowser.GetRows();
		mChosen.reset();
		const auto isThere = [&](const std::filesystem::path& path) { return std::ranges::find(mRows, path, &FileBrowser::Row::path) != mRows.end(); };
		if (const auto at = std::ranges::find(mRows, chosen, &FileBrowser::Row::path); !chosen.empty() && at != mRows.end())
			mChosen = (usize)(at - mRows.begin());
		std::erase_if(mPicked, [&](const std::filesystem::path& path) { return !isThere(path); });
	}

	std::string FileList::GetHint() const {
		if (!mBrowser.GetSearch().empty())
			return mBrowser.IsSearching() ? "Searching..." : "No matches";
		return "Add a folder with sounds/projects (or drop one here)";
	}

	void FileList::DrawRow(Painter& painter, usize index, const ui::Rect& area, bool hovered) {
		const FileBrowser::Row& row = mRows[index];
		const bool searching = !mBrowser.GetSearch().empty();
		const bool playing = row.path == mSession.GetPreview().GetFile();
		Face face;
		face.text = row.name;
		face.indent = (f32)row.depth * 12.0f;
		std::string tag;
		switch (row.kind) {
		case FileKind::Folder:
			face.icon = row.open ? Icon::CaretDown : Icon::CaretRight;
			face.tag = row.missing ? "not found" : row.loading ? "..." : row.empty ? "empty" : "";
			break;
		case FileKind::Audio:
			face.icon = playing ? Icon::Speaker : Icon::AudioFile;
			break;
		case FileKind::MIDI:
			face.icon = Icon::MIDIFile;
			break;
		case FileKind::Project:
			face.icon = Icon::ProjectFile;
			face.paint = theme::kTextMuted;
			break;
		}
		if (searching) {
			tag = PathText(row.path.parent_path().filename());
			face.tag = tag;
		}
		if (playing || row.missing) {
			face.paint = playing ? theme::kAccent : theme::kTextDim;
			face.iconPaint = face.paint;
		}
		if (IsPicked(row) && index != mChosen)
			painter.Fill(area, theme::kRaised);
		if (hovered) {
			const char* what = row.kind == FileKind::Folder ? "" : row.kind == FileKind::Project ? "\nDouble-click to open" : "\nDrag it into the song (or double-click for a new track)";
			SetHint(PathText(row.path) + what);
		}
		DrawFace(painter, index, area, hovered, face);
	}

	std::vector<std::filesystem::path> FileList::GetPicked(usize index) const {
		std::vector<std::filesystem::path> files;
		const bool many = IsPicked(mRows[index]);
		for (usize i = 0; i < mRows.size(); ++i) {
			const FileBrowser::Row& row = mRows[i];
			const bool counts = row.kind == FileKind::Audio || row.kind == FileKind::MIDI;
			if (counts && (many ? IsPicked(row) : i == index))
				files.push_back(row.path);
		}
		return files;
	}

	void FileList::OnRowPress(usize row, Vec2 at) {
		const KeyMod mods = GetMods();
		const std::optional<usize> before = mChosen;
		if (HasFlag(mods, KeyMod::Shift) && before) {
			mPicked.clear();
			for (usize i = std::min(*before, row); i <= std::max(*before, row) && i < mRows.size(); ++i)
				mPicked.push_back(mRows[i].path);
			mWorkspace.area = Area::Library;
			return;
		}
		if (HasFlag(mods, KeyMod::Ctrl)) {
			if (IsPicked(mRows[row]))
				std::erase(mPicked, mRows[row].path);
			else
				mPicked.push_back(mRows[row].path);
		} else if (!IsPicked(mRows[row])) {
			mPicked = {mRows[row].path};
		}
		LibraryList::OnRowPress(row, at);
	}

	void FileList::OnRowClick(usize row, Vec2) {
		if (HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Shift))
			return;
		mPicked = {mRows[row].path};
		if (mRows[row].kind == FileKind::Folder)
			mBrowser.SetOpen(mRows[row].path, !mRows[row].open);
		else if (mRows[row].kind == FileKind::Audio && mPreferences.previewFiles)
			TogglePreview(mRows[row].path);
		else
			mSession.GetPreview().Stop();
	}

	void FileList::OnMoved(usize row) {
		mPicked = {mRows[row].path};
		mSession.GetPreview().Stop();
		if (mRows[row].kind == FileKind::Audio && mPreferences.previewFiles)
			mSession.GetPreview().Play(mRows[row].path);
	}

	void FileList::Unfold(usize row, bool open) {
		if (mRows[row].kind == FileKind::Folder)
			mBrowser.SetOpen(mRows[row].path, open);
	}

	void FileList::OnRowDrag(usize row) {
		std::vector<std::filesystem::path> files = GetPicked(row);
		if (files.empty())
			return;
		const std::string text = files.size() == 1 ? mRows[row].name : std::format("{} files", files.size());
		mStudio.StartDrag({.files = std::move(files)}, text);
	}

	void FileList::TogglePreview(const std::filesystem::path& file) {
		if (mSession.GetPreview().GetFile() == file)
			mSession.GetPreview().Stop();
		else
			mSession.GetPreview().Play(file);
	}

	void FileList::Open(usize index) {
		if (index >= mRows.size())
			return;
		const FileBrowser::Row& row = mRows[index];
		mSession.GetPreview().Stop();
		if (row.kind == FileKind::Folder)
			mBrowser.SetOpen(row.path, !row.open);
		else if (row.kind == FileKind::Project)
			mStudio.GetFlow().Open(row.path);
		else
			Import(GetPicked(index));
	}

	void FileList::Import(std::vector<std::filesystem::path> files) {
		mSession.GetImport().Add(files, {}, mDocument.view.selectionStart, mWorkspace.tracks.GetFocus());
	}

	void FileList::AddRoot(const std::filesystem::path& path) {
		if (!mBrowser.AddRoot(path))
			return;
		mBrowser.SetOpen(path, true);
		SaveRoots();
		const std::vector<FileBrowser::Row>& rows = mBrowser.GetRows();
		if (const auto row = std::ranges::find(rows, path, &FileBrowser::Row::path); row != rows.end())
			Reveal((usize)(row - rows.begin()));
	}

	void FileList::SaveRoots() {
		mPreferences.libraryFolders.clear();
		for (const std::filesystem::path& root : mBrowser.GetRoots())
			mPreferences.libraryFolders.push_back(PathText(root));
	}

	void FileList::AddFolder() {
		if (mDialog.IsOpen())
			return;
		mDialog.Open(mStudio.GetNativeWindow(), {.kind = FileDialog::Kind::Folder, .title = "Add Folder to Library"}, [this](const std::filesystem::path& path) { AddRoot(path); });
	}

	bool FileList::OnDragOver(Vec2) {
		const std::vector<std::filesystem::path>& files = mStudio.GetDragItem().files;
		std::error_code error;
		return !files.empty() && std::ranges::all_of(files, [&](const std::filesystem::path& path) { return std::filesystem::is_directory(path, error) && !mBrowser.IsRoot(path); });
	}

	void FileList::OnDrop(Vec2 at) {
		if (!OnDragOver(at))
			return;
		for (const std::filesystem::path& path : mStudio.GetDragItem().files)
			AddRoot(path);
	}

	void FileList::OnMenu(std::optional<usize> index) {
		std::vector<ui::Widgets::MenuItem> items;
		const auto add = [&](std::string label, std::function<void()> action, bool separated = false) {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.onSelect = std::move(action);
			item.separatorBefore = separated;
			items.push_back(std::move(item));
		};
		if (index) {
			const FileBrowser::Row row = mRows[*index];
			if (!IsPicked(row))
				mPicked = {row.path};
			Choose(index);
			const std::vector<std::filesystem::path> files = GetPicked(*index);
			if (row.kind == FileKind::Audio) {
				const bool playing = mSession.GetPreview().GetFile() == row.path;
				add(playing ? "Stop" : "Play", [this, path = row.path] { TogglePreview(path); });
			}
			if (row.kind == FileKind::Project)
				add("Open Project", [this, path = row.path] { mStudio.GetFlow().Open(path); });
			if (!files.empty())
				add(files.size() == 1 ? "Insert on New Track" : "Insert on New Tracks", [this, files] { Import(files); });
			if (row.kind == FileKind::Folder)
				add("Refresh", [this, path = row.path] { mBrowser.Refresh(path); });
			add(std::format("Show in {}", GetExplorerName()), [path = row.path] { ShowInExplorer(path); });
			if (mBrowser.IsRoot(row.path))
				add("Remove from Library", [this, path = row.path] {
					mBrowser.RemoveRoot(path);
					SaveRoots();
				}, true);
		} else {
			add("Add Folder...", [this] { AddFolder(); });
			add("Refresh All", [this] { mBrowser.Refresh(); });
		}
		mStudio.OpenMenu(View::mLife, std::move(items));
	}
}
