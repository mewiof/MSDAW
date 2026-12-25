#include "Views/Library.h"

#include "Base/Text.h"
#include "DSP/Math.h"

#include <algorithm>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kLeast = 60.0f;
		constexpr f32 kSplitter = 5.0f;
		constexpr f64 kSearchSeconds = 0.25;

		f32 Divide(f32 height, f32 part) {
			const f32 room = std::max(height - kSplitter, 0.0f);
			return room < kLeast * 2.0f ? room / 2.0f : std::clamp(height * part, kLeast, room - kLeast);
		}
	}

	Library::Library(Studio& studio, ElementHandle parent) : View(studio), mRoot(mKit.Box(parent, "library")) {
		mRail = mKit.Box(mRoot, "rail");
		mKit.Picture(mRail, Icon::ChevronRight, 14.0f, theme::kTextMuted);
		GetContext().SetTooltip(mRail, "Show the library");
		GetContext().Events(mRail).onClick = [this] { mPreferences.libraryOpen = true; };

		mBody = mKit.Box(mRoot, "column fill");
		const ElementHandle head = mKit.Box(mBody, "library-head");
		const IconButton::Look tool = {.size = 12.0f, .classes = "tool-button"};
		IconButton(mKit, head, Icon::ChevronLeft, "Hide the library", [this] { mPreferences.libraryOpen = false; }, tool);
		mSearch = std::make_unique<SearchField>(mKit, mKit.Box(head, "column fill"), "Search", [this](std::string_view text) { Search(text); }, [this](Key key) { return PressSearchKey(key); });
		mSections = mKit.Box(mBody, "column fill");

		mDevicesSection = AddSection(Icon::Device, "Devices");
		mDevices = std::make_unique<DeviceList>(studio, mDevicesSection.box);
		mFirst = std::make_unique<Splitter>(mKit, mSections, true, [this] {
			mFrom = mPreferences.devicesSplit;
			mShared = mKit.GetBox(mSections).h;
		}, [this](f32 way) { mPreferences.devicesSplit = std::clamp(mFrom + way / mShared, 0.05f, 0.95f); });

		mPluginsSection = AddSection(Icon::Plug, "Plugins");
		mScan = IconButton(mKit, mPluginsSection.tools, Icon::Reset, "Scan for plugins", [this] { Scan(); }, tool);
		mPlugins = std::make_unique<PluginList>(studio, mPluginsSection.box);
		mSecond = std::make_unique<Splitter>(mKit, mSections, true, [this] {
			mFrom = mPreferences.pluginsSplit;
			mShared = mKit.GetBox(mSections).h - mKit.GetBox(mDevicesSection.box).h;
		}, [this](f32 way) { mPreferences.pluginsSplit = std::clamp(mFrom + way / mShared, 0.05f, 0.95f); });

		mFilesSection = AddSection(Icon::Folder, "Files");
		ParamSpec level;
		level.label = "Preview volume";
		level.minimum = -36.0;
		level.maximum = 6.0;
		level.unit = ParamUnit::Decibels;
		mLevel = std::make_unique<ValueBox>(studio, mFilesSection.tools, std::make_unique<NumberSource>(level, [this] { return (f64)mPreferences.previewDb; }, [this](f64 value, const void*) { mPreferences.previewDb = (f32)value; }), "library-level");
		mPreview = IconButton(mKit, mFilesSection.tools, Icon::Speaker, "Preview files on click", [this] {
			mPreferences.previewFiles = !mPreferences.previewFiles;
			mSession.GetPreview().Stop();
		}, tool);
		mFiles = std::make_unique<FileList>(studio, mFilesSection.box);
		IconButton(mKit, mFilesSection.tools, Icon::Plus, "Add a folder", [this] { mFiles->AddFolder(); }, tool);

		mLists = {mDevices.get(), mPlugins.get(), mFiles.get()};
		for (LibraryList* list : mLists) {
			list->onChoose = [this](LibraryList& chosen) {
				for (LibraryList* other : mLists) {
					if (other != &chosen)
						other->Choose(std::nullopt);
				}
			};
		}
		mStudio.SetTarget(Area::Library, this);
	}

	Library::~Library() {
		mStudio.SetTarget(Area::Library, nullptr);
	}

	Library::Section Library::AddSection(Icon icon, std::string_view title) {
		Section section;
		section.box = mKit.Box(mSections, "column");
		const ElementHandle head = mKit.Box(section.box, "section-head");
		mKit.Picture(head, icon, 13.0f, theme::kTextMuted);
		section.title = mKit.Label(head, title, "caption section-title");
		section.tools = mKit.Box(head, "row");
		return section;
	}

	void Library::PlaceSections() {
		const f32 height = mKit.GetBox(mSections).h;
		if (height <= 0.0f)
			return;
		const f32 devices = std::floor(Divide(height, mPreferences.devicesSplit));
		const f32 rest = height - devices - kSplitter;
		const f32 plugins = std::floor(Divide(rest, mPreferences.pluginsSplit));
		mKit.SetHeight(mDevicesSection.box, devices);
		mKit.SetHeight(mPluginsSection.box, plugins);
		mKit.SetHeight(mFilesSection.box, std::max(rest - plugins - kSplitter, 0.0f));
	}

	void Library::Place() {
		const bool open = mPreferences.libraryOpen;
		mKit.SetShown(mRail, !open);
		mKit.SetShown(mBody, open);
		mKit.SetWidth(mRoot, open ? mPreferences.libraryWidth : theme::kLibraryRail);
	}

	void Library::Update() {
		if (!mPreferences.libraryOpen)
			mWorkspace.area = mWorkspace.area == Area::Library ? Area::Arrangement : mWorkspace.area;
		else
			PlaceSections();

		if (mSearchAt >= 0.0 && mStudio.GetSeconds() > mSearchAt) {
			mSearchAt = -1.0;
			mFiles->SetSearch(mText);
		}
		for (LibraryList* list : mLists)
			list->Update();
		mSession.GetEngine().GetPreview().SetLevel((f32)dsp::DbToGain(mPreferences.previewDb));

		mPreview.SetOn(mPreferences.previewFiles);
		mPreview.SetIcon(mPreferences.previewFiles ? Icon::Speaker : Icon::SpeakerOff);
		mKit.SetText(mFilesSection.title, mFiles->IsCut() ? std::format("Files (first {})", FileBrowser::kMaxFound) : "Files");
		const PluginScanner& scanner = mSession.GetScanner();
		mScan.SetIcon(scanner.IsRunning() ? Icon::Close : Icon::Reset);
		mScan.SetTooltip(scanner.IsRunning() ? "Stop the scan" : "Scan for plugins");
		std::string title = "Plugins";
		if (scanner.IsRunning()) {
			const PluginScanner::Progress progress = scanner.GetProgress();
			title += progress.total ? std::format(", {} of {}", progress.done, progress.total) : ", looking";
		}
		mKit.SetText(mPluginsSection.title, title);
	}

	void Library::Scan() {
		if (mSession.GetScanner().IsRunning()) {
			mSession.CancelScan();
			return;
		}
		std::vector<std::filesystem::path> folders;
		for (const std::string& folder : mPreferences.pluginFolders)
			folders.push_back(TextPath(folder));
		mSession.Scan(std::move(folders), PluginScanner::Depth::Changed);
	}

	void Library::Focus() {
		mPreferences.libraryOpen = true;
		mKit.SetShown(mBody, true);
		mSearch->Focus();
	}

	void Library::Search(std::string_view text) {
		mText = text;
		mDevices->SetSearch(mText);
		mPlugins->SetSearch(mText);
		mFiles->Choose(std::nullopt);
		mSearchAt = Trim(text).empty() ? 0.0 : mStudio.GetSeconds() + kSearchSeconds;
		if (Trim(text).empty())
			return;
		if (mDevices->GetCount() > 0)
			mDevices->Choose(0);
		else if (mPlugins->GetCount() > 0)
			mPlugins->Choose(0);
	}

	bool Library::PressSearchKey(Key key) {
		switch (key) {
		case Key::Up:
			Move(-1);
			return true;
		case Key::Down:
			Move(1);
			return true;
		case Key::Enter:
			if (LibraryList* list = GetList()) {
				mStudio.Later(mLife, [this, list] {
					if (list->GetChosen())
						list->Open(*list->GetChosen());
					GetContext().ClearFocus();
				});
			}
			return true;
		case Key::Escape:
			mStudio.Later(mLife, [this, empty = mText.empty()] {
				if (empty)
					GetContext().ClearFocus();
				else
					mSearch->Clear();
			});
			return true;
		default:
			return false;
		}
	}

	LibraryList* Library::GetList() {
		const auto found = std::ranges::find_if(mLists, [](const LibraryList* list) { return list->GetChosen().has_value(); });
		return found == mLists.end() ? nullptr : *found;
	}

	void Library::Move(i32 rows) {
		const auto at = std::ranges::find(mLists, GetList());
		if (at != mLists.end() && (*at)->Move(rows))
			return;
		const i64 count = (i64)mLists.size();
		for (i64 i = at != mLists.end() ? at - mLists.begin() + rows : rows > 0 ? 0 : count - 1; i >= 0 && i < count; i += rows) {
			if (mLists[(usize)i]->Move(rows))
				return;
		}
	}

	bool Library::PressKey(const KeyPress& press) {
		if (press.ctrl || press.shift || press.alt)
			return false;
		LibraryList* list = GetList();
		if (press.key == "Up" || press.key == "Down")
			Move(press.key == "Up" ? -1 : 1);
		else if (list && (press.key == "Left" || press.key == "Right"))
			list->Unfold(*list->GetChosen(), press.key == "Right");
		else if (list && press.key == "Enter")
			list->Open(*list->GetChosen());
		else
			return false;
		return true;
	}

	bool Library::CanRun(Command command) const {
		return command == Command::Cancel && !mSession.GetPreview().GetFile().empty();
	}

	void Library::Run(Command) {
		mSession.GetPreview().Stop();
	}
}
