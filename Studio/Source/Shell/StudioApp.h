#pragma once

#include "Shalltear.h"

#include "App/Studio.h"
#include "Audio/MasterOutput.h"
#include "Host/CloseGuard.h"
#include "Host/SystemLoop.h"
#include "Shell/Shell.h"

#include <memory>

namespace daw {
	class StudioApp : public Behavior {
	public:
		SLT_REFLECT_COMPONENT(StudioApp, Behavior)
		SLT_END_REFLECT()
	protected:
		void OnEnable() override;
		void OnDisable() override;
		void OnUpdate() override;
		void OnLateUpdate() override;
	private:
		static void RunFrame(void* app);
		void Refresh();
		void ShowCursor();
		void SetPace();
		void OnFilesDropped(const FilesDroppedEvent& event);

		std::unique_ptr<Studio> mStudio;
		std::unique_ptr<Shell> mShell;
		MasterOutput mOutput;
		CloseGuard mCloseGuard;
		SystemLoop mSystemLoop;
		i32* mBackgroundRate = nullptr;
		i32 mUsualRate = 0;
	};
}
