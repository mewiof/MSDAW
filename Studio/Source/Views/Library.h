#pragma once

#include "Kit/SearchField.h"
#include "Kit/Splitter.h"
#include "Views/LibraryList.h"
#include "Views/ValueControl.h"

#include <array>

namespace daw {
	class Library final : View, public CommandTarget {
	public:
		Library(Studio& studio, ElementHandle parent);
		~Library();

		void Place();
		void Update();
		void Focus();

		bool CanRun(Command command) const override;
		void Run(Command command) override;
		bool PressKey(const KeyPress& press) override;
	private:
		struct Section {
			ElementHandle box;
			ElementHandle title;
			ElementHandle tools;
		};
		Section AddSection(Icon icon, std::string_view title);
		void Search(std::string_view text);
		bool PressSearchKey(Key key);
		void Move(i32 rows);
		LibraryList* GetList();
		void Scan();
		void PlaceSections();

		ElementHandle mRoot;
		ElementHandle mRail;
		ElementHandle mBody;
		std::unique_ptr<SearchField> mSearch;
		ElementHandle mSections;
		Section mDevicesSection;
		std::unique_ptr<DeviceList> mDevices;
		std::unique_ptr<Splitter> mFirst;
		Section mPluginsSection;
		std::unique_ptr<PluginList> mPlugins;
		IconButton mScan;
		std::unique_ptr<Splitter> mSecond;
		Section mFilesSection;
		std::unique_ptr<FileList> mFiles;
		std::unique_ptr<ValueBox> mLevel;
		IconButton mPreview;
		std::array<LibraryList*, 3> mLists{};

		std::string mText;
		f64 mSearchAt = -1.0;
		f32 mFrom = 0.0f;
		f32 mShared = 1.0f;
	};
}
