#pragma once

#include "App/View.h"
#include "Kit/CheckBox.h"
#include "Kit/Dialog.h"
#include "Kit/FileDialog.h"
#include "Kit/ProgressBar.h"
#include "Screen/ExportRange.h"
#include "Views/ValueControl.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace daw {
	class ExportDialog final : View {
	public:
		explicit ExportDialog(Studio& studio) : View(studio), mDialog(mKit) {}

		bool CanOpen() const { return !mDialog.IsOpen() && !mSession.IsExporting(); }
		void Open();
		void Update();
	private:
		struct Form {
			std::unique_ptr<ChoiceBox> range;
			ElementHandle span;
			std::unique_ptr<ChoiceBox> format;
			std::unique_ptr<ChoiceBox> rate;
			std::unique_ptr<CheckBox> dither;
			std::unique_ptr<CheckBox> tail;
			ElementHandle name;
			ElementHandle folder;
		};

		std::unique_ptr<ChoiceBox> AddChoice(ElementHandle body, std::string_view name, std::vector<std::string> choices, std::function<u32()> get, std::function<void(u32)> set, ElementHandle* rest = nullptr);
		std::filesystem::path MakePath() const;
		void Browse();
		void UpdateForm();
		void Start();
		void ShowProgress(const std::filesystem::path& path);
		void HideProgress();
		void ShowResult(const Session::ExportResult& result);

		Dialog mDialog;
		FileDialog mFiles;
		std::optional<Form> mForm;
		ExportRange mRange = ExportRange::Song;
		std::filesystem::path mPath;

		std::unique_ptr<ProgressBar> mProgress;
		ElementHandle mLeft;
		f64 mBegan = 0.0;
		bool mAsked = false;
	};
}
