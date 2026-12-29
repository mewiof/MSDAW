#include "Shell/StudioApp.h"

#include "Base/Log.h"
#include "Base/Process.h"
#include "Base/Text.h"
#include "Host/EditorWindow.h"
#include "Host/FileDrops.h"

#include "Shalltear/Core/Frame/FrameStages.h"

namespace daw {
	namespace {
#ifndef MSDAW_CONSOLE
		// setting of the engine (it reads it every frame)
		i32* FindBackgroundRate() {
			Vector<SettingsCategoryInfo> categories;
			Settings::GetCategories(categories);
			for (const SettingsCategoryInfo& category : categories) {
				for (u32 i = 0; category.path == "Player" && i < category.type->fieldCount; ++i) {
					if (category.type->fields[i].name == StringHash("backgroundFrameRate"))
						return (i32*)category.type->fields[i].addrFn(category.live);
				}
			}
			return nullptr;
		}
#endif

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
			mSystemLoop.Hold(window->GetNativeHandle().window);
			if (!HasFlag(window->GetFlags(), WindowFlags::AcceptFileDrops))
				AcceptFileDrops(window->GetNativeHandle().display, window->GetNativeHandle().window);
			// a dialog of a plugin can also run a loop in the middle of a frame
			FrameStages::Register(FrameStage::Update, FrameStagePosition::Early, [](const FrameStageArgs&, void*) { WindowSystem::SetModalTickCallback(nullptr, nullptr); }, nullptr, this);
			FrameStages::Register(FrameStage::Render, FrameStagePosition::Late, [](const FrameStageArgs&, void* app) { WindowSystem::SetModalTickCallback(&RunFrame, app); }, this, this);
			mBackgroundRate = FindBackgroundRate();
			mUsualRate = mBackgroundRate ? *mBackgroundRate : 0;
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
		mSystemLoop.Release();
		if (FrameStages::UnregisterOwnedBy(this) > 0)
			WindowSystem::SetModalTickCallback(nullptr, nullptr);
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

	// the engine runs these only in its editor
	void StudioApp::RunFrame(void* app) {
		Studio& studio = *static_cast<StudioApp*>(app)->mStudio;
		studio.SetInSystemLoop(true);
		for (const FrameStage stage : FRAME_STAGES) {
			if (stage != FrameStage::FixedUpdate)
				FrameStages::Run(stage, {});
		}
		studio.SetInSystemLoop(false);
	}

	void StudioApp::OnUpdate() {
		if (!mStudio)
			return;
		if (!mStudio->IsInSystemLoop())
			mSystemLoop.Leave();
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
		SetPace();
	}

	void StudioApp::Refresh() {
		mStudio->Update();
		mOutput.Update(mStudio->GetSeconds());
		mShell->SetAudioRunning(mOutput.IsRunning());
		mShell->Update();
	}

	void StudioApp::SetPace() {
		// the engine doesn't know plugin windows (would run them + the app at the background rate)
		if (mBackgroundRate)
			*mBackgroundRate = EditorWindow::HasFocus() ? 0 : mUsualRate;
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
