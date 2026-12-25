#pragma once

#include "Kit/Dialog.h"
#include "Kit/FileDialog.h"
#include "Session/Recovery.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace daw {
	class Studio;

	class ProjectFlow {
	public:
		explicit ProjectFlow(Studio& studio);

		void Start(const std::filesystem::path& project);
		void Update();

		void New();
		void Open();
		void Open(const std::filesystem::path& path);
		void Save();
		void SaveAs();
		void Exit();
		bool IsBusy() const { return mDialog.IsOpen() || mFiles.IsOpen(); }

		FileDialog& GetFiles() { return mFiles; }
	private:
		void Ask(std::function<void()> next);
		void LoadNext(const std::filesystem::path& path);
		void Load(const std::filesystem::path& path);
		void Write(const std::filesystem::path& path, const std::function<void()>& next);
		void AskForName(std::function<void()> next);
		void OfferRecovery();
		void ShowWarnings(std::string_view title, const std::vector<std::string>& warnings);

		Studio& mStudio;
		Dialog mDialog;
		FileDialog mFiles;
		std::vector<Recovery::Copy> mCopies;
		std::string mTitle;
	};
}
