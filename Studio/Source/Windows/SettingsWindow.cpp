#include "Windows/SettingsWindow.h"

#include "App/Explorer.h"
#include "Base/File.h"
#include "Base/Text.h"
#include "Input/MIDIInput.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kScales[] = {0.75f, 0.9f, 1.0f, 1.1f, 1.25f, 1.5f, 1.75f, 2.0f};
	}

	SettingsWindow::SettingsWindow(Studio& studio, ElementHandle root) : View(studio), mWindow(mKit, root, "Settings", Vec2(470.0f, 400.0f)) {
		constexpr const char* kNames[] = {"Sound", "Keys and MIDI", "Plugins", "App"};
		const ElementHandle tabs = mKit.Box(mWindow.GetBody(), "panel-tabs");
		for (usize i = 0; i < mTabs.size(); ++i) {
			mTabs[i] = mKit.Box(tabs, "tab");
			mKit.Label(mTabs[i], kNames[i], "tab-name");
			GetContext().Events(mTabs[i]).onClick = [this, i] { mPage = (Page)i; };
			mPages[i] = mKit.Box(mWindow.GetBody(), "settings-page");
		}
		MakeSound(mPages[(usize)Page::Sound]);
		MakeKeys(mPages[(usize)Page::Keys]);
		MakePlugins(mPages[(usize)Page::Plugins]);
		MakeApp(mPages[(usize)Page::App]);
	}

	void SettingsWindow::Update() {
		mStudio.Report(mFiles.Update());
		mWindow.Update();
		if (!mWindow.IsOpen())
			return;
		for (usize i = 0; i < mTabs.size(); ++i) {
			mKit.SetClass(mTabs[i], "tab-on", (usize)mPage == i);
			mKit.SetShown(mPages[i], (usize)mPage == i);
		}
		switch (mPage) {
		case Page::Sound:
			UpdateSound();
			break;
		case Page::Keys:
			UpdateKeys();
			break;
		case Page::Plugins:
			UpdatePlugins();
			break;
		case Page::App:
			UpdateApp();
			break;
		default:
			break;
		}
	}

	ElementHandle SettingsWindow::AddRow(ElementHandle page, std::string_view name) {
		const ElementHandle row = mKit.Box(page, "form-row");
		mKit.Label(row, name, "form-label");
		return row;
	}

	void SettingsWindow::AddCheck(ElementHandle page, std::string text, bool Preferences::*setting) {
		mChecks.push_back(std::make_unique<CheckBox>(mKit, page, std::move(text), [this, setting] { return mPreferences.*setting; }, [this, setting](bool on) { mPreferences.*setting = on; }));
	}

	std::unique_ptr<ChoiceBox> SettingsWindow::AddChoice(ElementHandle parent, std::vector<std::string> choices, std::function<u32()> get, std::function<void(u32)> set) {
		return std::make_unique<ChoiceBox>(mStudio, parent, std::make_unique<NumberSource>(MakeChoice("", std::move(choices)), [get] { return (f64)get(); }, [set](f64 value, const Gesture&) { set((u32)value); }), "value-box form-control");
	}

	void SettingsWindow::MakeSound(ElementHandle page) {
		mOutput = mKit.Label(AddRow(page, "Output"), "", "label");
		mKit.Label(page, "Default device of the system. Change it in the system's settings.", "form-note");
		mFollow = AddChoice(AddRow(page, "Follow"), {"Page by page", "Continuously"}, [this] { return (u32)mPreferences.followMode; }, [this](u32 choice) { mPreferences.followMode = (Preferences::Follow)choice; });
		mKit.Label(page, "How the arrangement scrolls with the playhead.", "form-note");
		AddCheck(page, "Play notes that started before the marker", &Preferences::chaseNotes);
	}

	void SettingsWindow::UpdateSound() {
		mKit.SetText(mOutput, std::format("System default, {:g} kHz", mEngine.GetSampleRate() / 1000.0));
	}

	void SettingsWindow::MakeKeys(ElementHandle page) {
		AddCheck(page, "Play notes on the computer's keyboard (M)", &Preferences::computerKeyboard);
		mKit.Label(page, "A-L: white keys, W-P: black keys, Z/X: octave, C/V: velocity.", "form-note");
		mKit.Label(page, "MIDI keyboards", "form-title");
		mNoInputs = mKit.Label(page, "None connected", "form-note");
		mInputs = mKit.Scroller(page, "settings-inputs");
	}

	void SettingsWindow::UpdateKeys() {
		if (mStudio.GetSeconds() - mLooked < 1.0)
			return;
		mLooked = mStudio.GetSeconds();
		std::vector<std::string> names = MIDIInput::GetDevices();
		mKit.SetShown(mNoInputs, names.empty());
		if (names == mInputNames)
			return;
		mInputNames = std::move(names);
		mInputChecks.clear();
		for (const std::string& name : mInputNames) {
			const auto get = [this, name] { return std::ranges::find(mPreferences.ignoredInputs, name) == mPreferences.ignoredInputs.end(); };
			const auto set = [this, name](bool on) {
				std::erase(mPreferences.ignoredInputs, name);
				if (!on)
					mPreferences.ignoredInputs.push_back(name);
			};
			mInputChecks.push_back(std::make_unique<CheckBox>(mKit, mInputs, name, get, set));
		}
	}

	void SettingsWindow::MakePlugins(ElementHandle page) {
		if (EditorWindow::kScales) {
			AddCheck(page, "Sharp plugin windows", &Preferences::nativeEditors);
			mKit.Label(page, "If off, Windows scales them (blurry). A plugin's menu can override this.", "form-note");
		}
		mKit.Label(page, "Plugin folders", "form-title");
		mFolders = std::make_unique<Folders>(*this, page);
		const ElementHandle bar = mKit.Box(page, "form-row");
		mKit.Button(bar, "Add Folder...", [this] { AddFolder(); }, "button small-button");
		mScan = mKit.Button(bar, "", [this] {
			if (mSession.GetScanner().IsRunning())
				mSession.CancelScan();
			else
				Scan(PluginScanner::Depth::Failed);
		}, "button small-button");
		GetContext().SetTooltip(mScan, "Scan new/changed/failed files");
		mScanAll = mKit.Button(bar, "Scan All Again", [this] { Scan(PluginScanner::Depth::Everything); }, "button small-button");
		mFound = mKit.Label(bar, "", "caption fill");
	}

	void SettingsWindow::Scan(PluginScanner::Depth depth) {
		std::vector<std::filesystem::path> folders;
		for (const std::string& folder : mPreferences.pluginFolders)
			folders.push_back(TextPath(folder));
		mSession.Scan(std::move(folders), depth);
	}

	void SettingsWindow::AddFolder() {
		if (mFiles.IsOpen())
			return;
		FileDialog::Settings settings;
		settings.kind = FileDialog::Kind::Folder;
		settings.title = "Plugin Folder";
		mFiles.Open(mStudio.GetNativeWindow(), std::move(settings), [this](const std::filesystem::path& picked) {
			const std::string folder = PathText(picked);
			if (std::ranges::none_of(mPreferences.pluginFolders, [&](const std::string& known) { return MakePathKey(known) == MakePathKey(folder); }))
				mPreferences.pluginFolders.push_back(folder);
		});
	}

	void SettingsWindow::UpdatePlugins() {
		const bool running = mSession.GetScanner().IsRunning();
		mKit.SetText(mScan, running ? "Stop" : "Scan");
		mKit.SetShown(mScanAll, !running);
		if (running) {
			const PluginScanner::Progress progress = mSession.GetScanner().GetProgress();
			mKit.SetText(mFound, progress.total ? std::format("{} of {}", progress.done, progress.total) : "Searching");
			return;
		}
		const PluginCatalog& catalog = mSession.GetCatalog();
		const usize failed = (usize)std::ranges::count_if(catalog.GetFiles(), [](const ScannedFile& file) { return !file.error.empty(); });
		mKit.SetText(mFound, failed ? std::format("{} found, {} failed", catalog.GetPlugins().size(), failed) : std::format("{} found", catalog.GetPlugins().size()));
	}

	void SettingsWindow::Folders::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) {
		if (hovered) {
			painter.Fill(area, theme::kGhostHover);
			const bool lit = GetMouse().x >= area.w - 20.0f;
			painter.Icon(Icon::Close, area.x + area.w - 11.0f, area.y + area.h / 2.0f, 11.0f, lit ? theme::kText : theme::kTextMuted);
			if (lit)
				SetHint("Remove folder");
		}
		const std::string& folder = mWindow.mPreferences.pluginFolders[row];
		painter.Text({area.x + 8.0f, area.y, area.w - 30.0f, area.h}, folder, {.size = theme::kFontCaption, .paint = theme::kText});
	}

	void SettingsWindow::Folders::OnRowClick(usize row, Vec2 at) {
		if (at.x >= GetRowWidth() - 20.0f)
			mWindow.mPreferences.pluginFolders.erase(mWindow.mPreferences.pluginFolders.begin() + (i64)row);
	}

	void SettingsWindow::MakeApp(ElementHandle page) {
		std::vector<std::string> names;
		for (const f32 scale : kScales)
			names.push_back(std::format("{:.0f} %", scale * 100.0f));
		const auto get = [this] {
			const auto nearest = std::ranges::min_element(kScales, {}, [&](f32 scale) { return std::abs(scale - mPreferences.interfaceScale); });
			return (u32)(nearest - std::begin(kScales));
		};
		mScale = AddChoice(AddRow(page, "Size"), std::move(names), get, [this](u32 choice) { mPreferences.interfaceScale = kScales[choice]; });
		mKit.Label(page, "Multiplied by the system's display scale.", "form-note");
		AddCheck(page, "Let other apps on this computer control MSDAW", &Preferences::controlChannel);
		mControl = mKit.Label(page, "", "form-note");
		mKit.Label(page, "App folder", "form-title");
		mKit.Label(page, PathText(GetAppFolder()), "form-note");
		mKit.Button(mKit.Box(page, "row"), "Show Folder", [] { ShowInExplorer(GetAppFolder()); }, "button small-button");
	}

	void SettingsWindow::UpdateApp() {
		const ControlServer& control = mStudio.GetControl();
		std::string state = "For scripts/assistants (see Tools/mcp).";
		if (control.IsRunning())
			state = std::format("Port {}, {} connected.", control.GetPort(), control.GetClientCount());
		mKit.SetText(mControl, state);
	}
}
