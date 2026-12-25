#pragma once

#include "Base/Status.h"
#include "Edit/Draft.h"
#include "Edit/History.h"
#include "Format/ProjectFile.h"
#include "Model/View.h"

#include <filesystem>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace daw {
	class Document {
	public:
		Document() : mHistory(MakeProject()) {}

		const Project& Get() const { return *mHistory.GetCurrent(); }
		const Ref<Project>& GetRef() const { return mHistory.GetCurrent(); }
		const History& GetHistory() const { return mHistory; }

		ProjectView view;

		template <typename Edit>
		auto Apply(std::string label, Edit&& edit, std::string mergeKey = {}) {
			EndDrag();
			return Change(mHistory.GetCurrent(), edit, [&](Ref<Project> project) { mHistory.Commit(std::move(label), std::move(project), std::move(mergeKey)); });
		}

		template <typename Edit>
		auto Drag(const void* owner, std::string label, Edit&& edit) {
			if (owner != mDragOwner)
				EndDrag();
			mDragOwner = owner;
			mDragLabel = std::move(label);
			return Change(mHistory.GetGestureBase(), edit, [&](Ref<Project> project) { mHistory.UpdateGesture(std::move(project)); });
		}
		const void* GetDragOwner() const { return mDragOwner; }
		void EndDrag();
		void BreakMerge() { mHistory.BreakMerge(); }
		void CancelDrag();

		void Undo();
		void Redo();
		void JumpTo(usize step);
		void ClearHistory();

		template <typename Edit>
		void Amend(Edit&& edit) {
			mHistory.Amend(Run(mHistory.GetCurrent(), edit));
		}
		template <typename Edit>
		void Rewrite(Edit&& edit) {
			mHistory.Rewrite([&](const Ref<Project>& project) { return Run(project, edit); });
		}

		bool IsModified() const { return mHistory.IsModified(); }
		void Touch() { mHistory.Touch(); }

		void New();
		Status Open(const std::filesystem::path& path, std::vector<std::string>& warnings);
		Status Save(const std::filesystem::path& path) { return EndSave(path, BeginSave(path, GetRef())()); }
		// job can run on any thread (contents must not change), EndSave takes its result
		std::function<Status()> BeginSave(const std::filesystem::path& path, Ref<Project> contents);
		Status EndSave(const std::filesystem::path& path, Status status);
		bool IsSaving() const { return mHistory.IsSaving(); }
		const std::filesystem::path& GetPath() const { return mPath; }
		void Restore(ProjectFile file, const std::filesystem::path& path, std::string name);
		const std::string& GetName() const { return mName; }
		u32 GetSerial() const { return mSerial; }
	private:
		template <typename Edit>
		static Ref<Project> Run(const Ref<Project>& project, Edit& edit) {
			Draft draft(project);
			edit(draft);
			return draft.Finish();
		}

		template <typename Edit, typename Store>
		auto Change(const Ref<Project>& project, Edit& edit, Store&& store) {
			Draft draft(project);
			const auto finish = [&] {
				CopyView(draft.GetCopies());
				store(draft.Finish());
			};
			if constexpr (std::is_void_v<decltype(edit(draft))>) {
				edit(draft);
				finish();
			} else {
				auto result = edit(draft);
				finish();
				return result;
			}
		}

		void CopyView(const Draft::Copies& copies);
		void Take(ProjectFile file);

		History mHistory;
		const void* mDragOwner = nullptr;
		std::string mDragLabel;
		std::filesystem::path mPath;
		std::string mName = "Untitled";
		u32 mSerial = 0;
	};
}
