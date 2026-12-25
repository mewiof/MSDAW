#include "Edit/History.h"

#include "Edit/Compare.h"

namespace daw {
	void History::Reset(Ref<Project> project) {
		mSteps.clear();
		mSteps.push_back({"Open", std::move(project)});
		mIndex = 0;
		mGesture = nullptr;
		mMergeKey.clear();
		MarkSaved();
	}

	void History::Commit(std::string label, Ref<Project> project, std::string mergeKey) {
		mGesture = nullptr;
		Ref<Project>& current = mSteps[mIndex].project;
		if (HasSameContents(project, current)) {
			Follow(project, current);
			return;
		}
		mSteps.resize(mIndex + 1);
		if (!mergeKey.empty() && mergeKey == mMergeKey && mIndex > 0) {
			if (HasSameContents(project, mSteps[mIndex - 1].project)) {
				mSteps.pop_back();
				--mIndex;
				mMergeKey.clear();
			} else {
				current = std::move(project);
			}
			return;
		}
		mMergeKey = std::move(mergeKey);
		mSteps.push_back({std::move(label), std::move(project)});
		if (mSteps.size() > kDepth + 1)
			mSteps.erase(mSteps.begin());
		mIndex = mSteps.size() - 1;
	}

	void History::UpdateGesture(Ref<Project> project) {
		mGesture = std::move(project);
	}

	void History::EndGesture(std::string label) {
		if (Ref<Project> project = std::move(mGesture)) {
			mGesture = nullptr;
			mMergeKey.clear();
			Commit(std::move(label), std::move(project));
		}
	}

	void History::JumpTo(usize step) {
		mGesture = nullptr;
		mMergeKey.clear();
		if (step < mSteps.size())
			mIndex = step;
	}

	void History::Clear() {
		const Step current = {"Open", mSteps[mIndex].project};
		mSteps.assign(1, current);
		mIndex = 0;
		mMergeKey.clear();
	}

	void History::Follow(const Ref<Project>& version, const Ref<Project>& project) {
		if (mSaved == version)
			mSaved = project;
		for (Save& save : mSaves) {
			if (save.project == version)
				save.project = project;
		}
	}

	void History::Replace(Ref<Project>& version, Ref<Project> project) {
		Follow(version, project);
		version = std::move(project);
	}

	void History::Amend(Ref<Project> project) {
		Replace(mGesture ? mGesture : mSteps[mIndex].project, std::move(project));
	}

	void History::Rewrite(const std::function<Ref<Project>(const Ref<Project>& project)>& edit) {
		for (Step& step : mSteps)
			Replace(step.project, edit(step.project));
		if (mGesture)
			Replace(mGesture, edit(mGesture));
	}

	void History::BeginSave() {
		mSaves.push_back({GetCurrent()});
	}

	void History::EndSave(bool done) {
		const Save save = std::move(mSaves.front());
		mSaves.pop_front();
		if (done) {
			mSaved = save.project;
			mTouched = save.touched;
		}
	}

	void History::MarkSaved() {
		mSaved = GetCurrent();
		mTouched = false;
	}

	void History::Touch() {
		mTouched = true;
		for (Save& save : mSaves)
			save.touched = true;
	}
}
