#pragma once

#include "Model/Project.h"

#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace daw {
	class History {
	public:
		static constexpr usize kDepth = 200;

		explicit History(Ref<Project> project) { Reset(std::move(project)); }

		void Reset(Ref<Project> project);

		const Ref<Project>& GetCurrent() const { return mGesture ? mGesture : mSteps[mIndex].project; }

		void Commit(std::string label, Ref<Project> project, std::string mergeKey = {});
		void BreakMerge() { mMergeKey.clear(); }

		void UpdateGesture(Ref<Project> project);
		const Ref<Project>& GetGestureBase() const { return mSteps[mIndex].project; }
		void EndGesture(std::string label);
		void CancelGesture() { mGesture = nullptr; }

		bool CanUndo() const { return mIndex > 0; }
		bool CanRedo() const { return mIndex + 1 < mSteps.size(); }
		const std::string& GetUndoLabel() const { return mSteps[mIndex].label; }
		const std::string& GetRedoLabel() const { return mSteps[mIndex + 1].label; }
		void Undo() { JumpTo(mIndex - 1); }
		void Redo() { JumpTo(mIndex + 1); }

		usize GetStepCount() const { return mSteps.size(); }
		usize GetIndex() const { return mIndex; }
		const std::string& GetLabel(usize step) const { return mSteps[step].label; }
		void JumpTo(usize step);
		void Clear();

		void Amend(Ref<Project> project);
		void Rewrite(const std::function<Ref<Project>(const Ref<Project>& project)>& edit);

		bool IsModified() const { return mTouched || GetCurrent() != mSaved; }
		// edits between both aren't saved. Several can run (end in the same order)
		void BeginSave();
		void EndSave(bool done);
		bool IsSaving() const { return !mSaves.empty(); }
		void MarkSaved();
		void Touch();
	private:
		void Replace(Ref<Project>& version, Ref<Project> project);
		void Follow(const Ref<Project>& version, const Ref<Project>& project);

		struct Step {
			std::string label;
			Ref<Project> project;
		};
		struct Save {
			Ref<Project> project;
			bool touched = false;
		};

		std::vector<Step> mSteps;
		usize mIndex = 0;
		Ref<Project> mGesture;
		std::string mMergeKey;
		Ref<Project> mSaved;
		bool mTouched = false;
		std::deque<Save> mSaves;
	};
}
