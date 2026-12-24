#include "Views/MenuBar.h"

#include "Base/Text.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr const char* kCommunity = "https://pony.land/";
		constexpr f64 kGigabyte = 1024.0 * 1024.0 * 1024.0;
	}

	MenuBar::MenuBar(Studio& studio, ElementHandle parent) : View(studio) {
		const ElementHandle bar = mKit.Box(parent, "menu-bar");
		const auto menu = [this](const char* label, void (MenuBar::*fill)(Items&)) {
			ui::Widgets::MenuBarItemDesc desc;
			desc.label = label;
			desc.fill = [this, fill](Items& items) {
				(this->*fill)(items);
				mStudio.Defer(mLife, items);
			};
			return desc;
		};
		const ui::Widgets::MenuBarItemDesc menus[] = {menu("File", &MenuBar::FillFile), menu("Edit", &MenuBar::FillEdit), menu("Song", &MenuBar::FillSong), menu("Transport", &MenuBar::FillTransport), menu("View", &MenuBar::FillView)};
		ui::Widgets::MenuBar(GetContext(), bar, menus, UISystem::GetDefaultFont(), theme::kFontBody);

		const ElementHandle community = mKit.Button(bar, "Join Community", [] { Application::OpenURL(kCommunity); }, "menu-link menu-accent");
		GetContext().SetTooltip(community, std::format("Chat with me at {}", kCommunity));
		const ElementHandle notices = mKit.Button(bar, "Third Party", [this] { mStudio.Run(Command::ShowNotices); }, "menu-link");
		GetContext().SetTooltip(notices, "Open source projects used by MSDAW");

		mNotice = mKit.Label(bar, "", "notice");
		mProcessor = std::make_unique<LoadCell>(mKit, bar, "CPU");
		mMemory = std::make_unique<LoadCell>(mKit, bar, "RAM");
	}

	void MenuBar::Update() {
		const Studio::Notice& notice = mStudio.GetNotice();
		mKit.SetText(mNotice, notice.text);
		mKit.SetClass(mNotice, "notice-error", notice.error);

		mLoad.Update(mStudio.GetSeconds());
		const f64 memory = (f64)mLoad.GetMemory();
		const f64 physical = std::max((f64)mLoad.GetPhysicalMemory(), 1.0);
		mProcessor->Show(mLoad.GetCPU(), 0.4f, 0.85f, std::format("{:.0f}%", mLoad.GetCPU() * 100.0f));
		mMemory->Show((f32)(memory / physical), 0.4f, 0.8f, memory >= kGigabyte ? std::format("{:.2f} GB", memory / kGigabyte) : std::format("{:.0f} MB", memory * 1024.0 / kGigabyte));

		std::string tip = std::format("{:.1f}% of {} processors", mLoad.GetCPU() * 100.0f, mLoad.GetProcessors());
		if (tip != mProcessorTip)
			GetContext().SetTooltip(mProcessor->GetElement(), mProcessorTip = std::move(tip));
		tip = std::format("{:.2f} of {:.0f} GB (all apps: {:.0f}%)", memory / kGigabyte, physical / kGigabyte, mLoad.GetMemoryLoad() * 100.0f);
		if (tip != mMemoryTip)
			GetContext().SetTooltip(mMemory->GetElement(), mMemoryTip = std::move(tip));
	}

	void MenuBar::FillFile(Items& items) {
		items.push_back(mStudio.MakeItem(Command::NewProject));
		items.push_back(mStudio.MakeItem(Command::OpenProject));
		ui::Widgets::MenuItem recent;
		recent.label = "Open Recent";
		recent.enabled = !mPreferences.recentProjects.empty();
		for (const std::string& path : mPreferences.recentProjects) {
			ui::Widgets::MenuItem item;
			item.label = path;
			item.onSelect = [this, path] { mStudio.GetFlow().Open(TextPath(path)); };
			recent.children.push_back(std::move(item));
		}
		items.push_back(std::move(recent));
		items.push_back(mStudio.MakeItem(Command::SaveProject, true));
		items.push_back(mStudio.MakeItem(Command::SaveProjectAs));
		items.push_back(mStudio.MakeItem(Command::FindMissingFiles));
		items.push_back(mStudio.MakeItem(Command::ExportAudio, true));
		items.push_back(mStudio.MakeItem(Command::Exit, true));
	}

	void MenuBar::FillEdit(Items& items) {
		const History& history = mDocument.GetHistory();
		items.push_back(mStudio.MakeItem(Command::Undo));
		if (history.CanUndo())
			items.back().label = std::format("Undo {}", history.GetUndoLabel());
		items.push_back(mStudio.MakeItem(Command::Redo));
		if (history.CanRedo())
			items.back().label = std::format("Redo {}", history.GetRedoLabel());
		items.push_back(mStudio.MakeItem(Command::Cut, true));
		items.push_back(mStudio.MakeItem(Command::Copy));
		items.push_back(mStudio.MakeItem(Command::Paste));
		items.push_back(mStudio.MakeItem(Command::Duplicate));
		items.push_back(mStudio.MakeItem(Command::Delete));
		items.push_back(mStudio.MakeItem(Command::SelectAll));
		items.push_back(mStudio.MakeItem(Command::Rename, true));
		items.push_back(mStudio.MakeItem(Command::ToggleActive));
		items.push_back(mStudio.MakeItem(Command::Group, true));
		items.push_back(mStudio.MakeItem(Command::Ungroup));
	}

	void MenuBar::FillSong(Items& items) {
		items.push_back(mStudio.MakeItem(Command::AddTrack));
		items.push_back(mStudio.MakeItem(Command::AddClip));
		items.push_back(mStudio.MakeItem(Command::SplitClips));
		items.push_back(mStudio.MakeItem(Command::RenderTrack));
		items.push_back(mStudio.MakeItem(Command::Quantize, true));
		items.push_back(mStudio.MakeItem(Command::Legato));
	}

	void MenuBar::FillTransport(Items& items) {
		items.push_back(mStudio.MakeItem(Command::TogglePlay));
		items.back().checked = false;
		items.push_back(mStudio.MakeItem(Command::PlayFromMarker));
		items.push_back(mStudio.MakeItem(Command::Stop));
		items.push_back(mStudio.MakeItem(Command::ToggleRecord));
		items.push_back(mStudio.MakeItem(Command::ToggleLoop, true));
		items.push_back(mStudio.MakeItem(Command::LoopSelection));
		items.push_back(mStudio.MakeItem(Command::ToggleFollow));
		items.push_back(mStudio.MakeItem(Command::ToggleMetronome, true));
		items.push_back(mStudio.MakeItem(Command::TapTempo));
		items.push_back(mStudio.MakeItem(Command::ToggleKeyboard));
		items.push_back(mStudio.MakeItem(Command::RestoreAutomation, true));
		items.back().checked = false;
	}

	void MenuBar::FillView(Items& items) {
		items.push_back(mStudio.MakeItem(Command::ToggleLibrary));
		items.push_back(mStudio.MakeItem(Command::FindInLibrary));
		items.push_back(mStudio.MakeItem(Command::TogglePanel));
		items.push_back(mStudio.MakeItem(Command::SwitchPanel));
		items.push_back(mStudio.MakeItem(Command::ExpandClip));
		items.push_back(mStudio.MakeItem(Command::ShowLastParameter, true));
		items.push_back(mStudio.MakeItem(Command::ShowHistory, true));
		items.push_back(mStudio.MakeItem(Command::ShowSettings));
	}

	MenuBar::LoadCell::LoadCell(Kit& kit, ElementHandle parent, std::string_view name) : Canvas(kit, parent, "load-cell"), mName(name) {}

	void MenuBar::LoadCell::Show(f32 level, f32 warm, f32 hot, std::string text) {
		mLevel = std::clamp(level, 0.0f, 1.0f);
		mHeat = std::clamp((level - warm) / (hot - warm), 0.0f, 1.0f);
		mText = std::move(text);
	}

	void MenuBar::LoadCell::Draw(Painter& painter) {
		constexpr f32 kBar = 40.0f;
		const f32 height = painter.GetHeight();
		painter.Text({0.0f, 0.0f, 28.0f, height}, mName, {.size = theme::kFontCaption, .paint = theme::kTextDim});
		const f32 top = std::round(height / 2.0f) - 2.0f;
		painter.Fill({28.0f, top, kBar, 4.0f}, theme::kWell, 1.0f);
		if (mLevel > 0.0f)
			painter.Fill({28.0f, top, std::max(kBar * mLevel, 1.0f), 4.0f}, Mix(theme::kTextMuted, theme::kDanger, mHeat), 1.0f);
		painter.Text({28.0f + kBar + 6.0f, 0.0f, painter.GetWidth() - kBar - 34.0f, height}, mText, {.size = theme::kFontCaption, .paint = Mix(theme::kTextMuted, theme::kDanger, mHeat)});
	}
}
