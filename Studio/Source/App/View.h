#pragma once

#include "App/Studio.h"
#include "Kit/Life.h"

namespace daw {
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
