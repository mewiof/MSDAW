#pragma once

#include "App/View.h"
#include "Kit/CheckBox.h"
#include "Kit/FileDialog.h"
#include "Kit/FloatingWindow.h"
#include "Kit/ListView.h"
#include "Views/ValueControl.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace daw {
	class SettingsWindow final : View {
	public:
		SettingsWindow(Studio& studio, ElementHandle root);

		bool IsOpen() const { return mWindow.IsOpen(); }
		void SetOpen(bool open) { mWindow.SetOpen(open); }
		void Update();
	private:
		enum class Page : u8 {
			Sound,
			Keys,
			Plugins,
			App,
			Count
		};

		class Folders final : public ListView {
		public:
			Folders(SettingsWindow& window, ElementHandle parent) : ListView(window.mKit, parent, "settings-list"), mWindow(window) {}
		protected:
			usize GetRowCount() const override { return mWindow.mPreferences.pluginFolders.size(); }
			void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
			std::string GetHint() const override { return "No folders"; }
			void OnRowClick(usize row, Vec2 at) override;
		private:
			SettingsWindow& mWindow;
		};

		void MakeSound(ElementHandle page);
		void MakeKeys(ElementHandle page);
		void MakePlugins(ElementHandle page);
		void MakeApp(ElementHandle page);
		void UpdateSound();
		void UpdateKeys();
		void UpdatePlugins();
		void UpdateApp();

		ElementHandle AddRow(ElementHandle page, std::string_view name);
		void AddCheck(ElementHandle page, std::string text, bool Preferences::*setting);
		std::unique_ptr<ChoiceBox> AddChoice(ElementHandle parent, std::vector<std::string> choices, std::function<u32()> get, std::function<void(u32)> set);
		void AddFolder();
		void Scan(PluginScanner::Depth depth);

		FloatingWindow mWindow;
		Page mPage = Page::Sound;
		std::array<ElementHandle, (usize)Page::Count> mTabs;
		std::array<ElementHandle, (usize)Page::Count> mPages;
		std::vector<std::unique_ptr<CheckBox>> mChecks;

		ElementHandle mOutput;
		std::unique_ptr<ChoiceBox> mFollow;

		ElementHandle mInputs;
		ElementHandle mNoInputs;
		std::vector<std::string> mInputNames;
		std::vector<std::unique_ptr<CheckBox>> mInputChecks;
		f64 mLooked = -10.0;

		std::unique_ptr<Folders> mFolders;
		ElementHandle mScan;
		ElementHandle mScanAll;
		ElementHandle mFound;
		FileDialog mFiles;

		std::unique_ptr<ChoiceBox> mScale;
		ElementHandle mControl;
	};
}
