#include "Shell/StudioApp.h"

#include "Base/Log.h"
#include "Base/Process.h"
#include "Base/Text.h"

namespace daw {
	namespace {
		void WriteLog(LogLevel level, std::string_view message) {
			switch (level) {
			case LogLevel::Info:
				SLT_LOG_INFO("MSDAW", "{}", message);
				break;
			case LogLevel::Warning:
				SLT_LOG_WARN("MSDAW", "{}", message);
				break;
			case LogLevel::Error:
				SLT_LOG_ERROR("MSDAW", "{}", message);
				break;
			}
		}

		struct Arguments {
			std::filesystem::path project;
			bool control = false;
		};
		Arguments ReadArguments() {
			Arguments found;
#ifndef MSDAW_CONSOLE
			for (const std::string& argument : GetProcessArguments()) {
				const std::filesystem::path path = TextPath(argument);
				if (EqualsNoCase(PathText(path.extension()), ".msdaw"))
					found.project = path;
				found.control |= argument == "--control";
			}
#endif
			return found;
		}
	}

	void StudioApp::OnEnable() {
		UIPanelRenderer* panel = GetOwner()->GetComponent<UIPanelRenderer>().Get();
		ui::Context* context = panel ? panel->GetContext() : nullptr;
		if (!context) {
			SLT_LOG_ERROR("MSDAW", "the scene has no UI panel");
			return;
		}
		SetLogSink(WriteLog);
		const Handle<Window> window = WindowSystem::GetPrimaryWindow();
		mStudio = std::make_unique<Studio>(*context, window);
		mShell = std::make_unique<Shell>(*mStudio, panel->FindElement("root"));
		mStudio->onRefresh = [this] { Refresh(); };
		mOutput.Start(mStudio->GetSession().GetEngine());
		WindowEvents::FilesDropped.Subscribe(EventBus::GetGlobal(), Handle<StudioApp>(this), &StudioApp::OnFilesDropped);
#ifndef MSDAW_CONSOLE
		// in the editor the window isn't ours
		if (window.IsValid()) {
			mCloseGuard.Hold(window->GetNativeHandle().display, window->GetNativeHandle().window);
			if (mStudio->GetPreferences().maximized)
				window->Maximize();
		}
#endif
		const Arguments arguments = ReadArguments();
		if (arguments.control)
			mStudio->KeepControlOpen();
		mStudio->GetFlow().Start(arguments.project);
	}

	void StudioApp::OnDisable() {
		WindowEvents::FilesDropped.Unsubscribe(EventBus::GetGlobal(), GetInstanceId());
		mCloseGuard.Release();
		mOutput.Stop();
		mShell.reset();
		mStudio.reset();
		SetLogSink({});
	}

	void StudioApp::OnFilesDropped(const FilesDroppedEvent& event) {
		if (!mStudio || !(event.window == mStudio->GetWindow()))
			return;
		std::vector<std::filesystem::path> files;
		for (const auto& path : event.paths)
			files.push_back(TextPath(std::string_view(path)));
		mStudio->DropFiles(std::move(files), Vec2((f32)event.clientPosPx.x, (f32)event.clientPosPx.y));
	}

	void StudioApp::OnUpdate() {
		if (!mStudio)
			return;
		if (UIPanelRenderer* panel = GetOwner()->GetComponent<UIPanelRenderer>().Get(); panel && panel->GetPanelSettings().IsValid())
			panel->GetPanelSettings()->scale = mStudio->GetPreferences().interfaceScale;
		mStudio->HandleKeys();
	}

	void StudioApp::OnLateUpdate() {
		if (!mStudio)
			return;
		if (mCloseGuard.TakeRequest())
			mStudio->GetFlow().Exit();
		mStudio->HandleClicks();
		Refresh();
		ShowCursor();
	}

	void StudioApp::Refresh() {
		mStudio->Update();
		mOutput.Update(mStudio->GetSeconds());
		mShell->SetAudioRunning(mOutput.IsRunning());
		mShell->Update();
	}

	void StudioApp::ShowCursor() {
#ifndef MSDAW_CONSOLE
		// the engine does this for the editor's windows only
		mStudio->GetKit().Settle();
		if (const Handle<Window> window = mStudio->GetWindow(); window.IsValid()) {
			window->SetCursor(mStudio->GetKit().GetContext().GetDesiredCursor());
			window->SetCursorMode(mStudio->GetKit().GetContext().GetPointerClaimMode());
		}
#endif
	}
}

SLT_REGISTER_TYPE(daw::StudioApp)
