#pragma once

#include "App/View.h"
#include "Kit/Dialog.h"
#include "Kit/FileDialog.h"
#include "Kit/ListView.h"
#include "Library/FileSearch.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace daw {
	class MissingFiles final : View {
	public:
		explicit MissingFiles(Studio& studio) : View(studio), mDialog(mKit) {}
		~MissingFiles() { StopSearch(); }

		bool CanOpen() const { return !mDialog.IsOpen() && !mSession.GetMissingFiles().empty(); }
		void Open();
		void Update();
	private:
		class List final : public ListView {
		public:
			List(MissingFiles& owner, ElementHandle parent) : ListView(owner.mKit, parent, "missing-list"), mOwner(owner) {}
		protected:
			usize GetRowCount() const override { return mOwner.mMissing.size(); }
			void DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) override;
			void OnRowClick(usize row, Vec2) override { mOwner.Locate(mOwner.mMissing[row]); }
		private:
			MissingFiles& mOwner;
		};

		void Locate(const std::string& file);
		void PickFolder();
		void Search(const std::filesystem::path& folder);
		void StopSearch();

		Dialog mDialog;
		FileDialog mFiles;
		std::vector<std::string> mMissing;
		std::unique_ptr<List> mList;
		ElementHandle mState;
		ElementHandle mSearch;
		std::shared_ptr<std::atomic<bool>> mCancel;
		u32 mAsked = 0;
	};
}
