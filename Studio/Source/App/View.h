#pragma once

#include "App/Studio.h"
#include "Kit/Life.h"

#include <string>

namespace daw {
	struct Gesture {
		// of a mouse drag
		const void* owner = nullptr;
		// edits in a row with the same key are 1 undo step
		std::string mergeKey = {};
	};

	class View {
	protected:
		explicit View(Studio& studio) : mStudio(studio), mKit(studio.GetKit()), mSession(studio.GetSession()), mDocument(mSession.GetDocument()), mEngine(mSession.GetEngine()), mWorkspace(studio.GetWorkspace()), mPreferences(studio.GetPreferences()) {}
		~View() = default;

		ui::Context& GetContext() { return mKit.GetContext(); }
		template <typename Edit>
		void Change(const void* owner, std::string label, Edit&& edit) {
			if (owner)
				mDocument.Drag(owner, std::move(label), edit);
			else
				mDocument.Apply(std::move(label), edit);
		}
		template <typename Edit>
		void Change(const Gesture& gesture, std::string label, Edit&& edit) {
			if (gesture.owner)
				mDocument.Drag(gesture.owner, std::move(label), edit);
			else
				mDocument.Apply(std::move(label), edit, gesture.mergeKey);
		}

		Studio& mStudio;
		Kit& mKit;
		Session& mSession;
		Document& mDocument;
		AudioEngine& mEngine;
		Workspace& mWorkspace;
		Preferences& mPreferences;
		Life mLife;
	};
}
