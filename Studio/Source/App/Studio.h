#pragma once

#include "App/LiveInput.h"
#include "App/ProjectFlow.h"
#include "Control/ControlCommands.h"
#include "Control/ControlServer.h"
#include "Kit/Entry.h"
#include "Kit/Kit.h"
#include "Kit/Life.h"
#include "Screen/Commands.h"
#include "Screen/Workspace.h"
#include "Session/Preferences.h"
#include "Session/Session.h"

#include <array>
#include <string>
#include <vector>

namespace daw {
	class CommandTarget {
	public:
		virtual bool CanRun(Command command) const = 0;
		virtual void Run(Command command) = 0;
		virtual bool IsOn(Command) const { return false; }
		virtual bool PressKey(const KeyPress&) { return false; }
	protected:
		~CommandTarget() = default;
	};

	class ValueTarget {
	public:
		virtual void StartTyping() = 0;
	protected:
		~ValueTarget() = default;
	};

	struct DragItem {
		Ref<Device> device = {};
		std::vector<std::filesystem::path> files = {};
		std::vector<DeviceID> devices = {};
		std::vector<TrackID> tracks = {};
	};

	class Studio {
	public:
		Studio(ui::Context& context, Handle<Window> window);
		~Studio();
		Studio(const Studio&) = delete;
		Studio& operator=(const Studio&) = delete;

		// session + views (they must match the document before the next input)
		std::function<void()> onRefresh;
		// before the UI gets this frame's input
		void HandleKeys();
		// after the UI got it
		void HandleClicks();
		void Update();
		// a plugin can wait on the stack for its menu there (jobs that could unload it have to wait too)
		void SetInSystemLoop(bool inLoop) { mInSystemLoop = inLoop; }
		bool IsInSystemLoop() const { return mInSystemLoop; }

		Kit& GetKit() { return mKit; }
		Entry& GetEntry() { return mEntry; }
		Handle<Window> GetWindow() const { return mWindow; }
		void* GetNativeWindow() const { return mWindow.IsValid() ? mWindow->GetNativeHandle().window : nullptr; }
		Session& GetSession() { return mSession; }
		Document& GetDocument() { return mSession.GetDocument(); }
		const Project& GetProject() { return mSession.GetDocument().Get(); }
		Workspace& GetWorkspace() { return mWorkspace; }
		Preferences& GetPreferences() { return mPreferences; }
		LiveInput& GetLive() { return mLive; }
		ProjectFlow& GetFlow() { return mFlow; }
		const ControlServer& GetControl() const { return mControl; }
		void KeepControlOpen() { mKeepControl = true; }
		f64 GetSeconds() const { return mSeconds; }
		const TempoMap& GetTempo();
		u32 GetTempoRevision() { return GetTempo(), mTempoRevision; }

		void SetTarget(Area area, CommandTarget* target) { mTargets[(usize)area] = target; }
		void SetShell(CommandTarget* shell) { mShell = shell; }
		bool CanRun(Command command);
		void Run(Command command);
		bool IsOn(Command command);
		ui::Widgets::MenuItem MakeItem(Command command, bool separated = false);
		void Later(const Life& life, std::function<void()> action) { mLater.push_back(life.Guard(std::move(action))); }
		void Defer(const Life& life, std::span<ui::Widgets::MenuItem> items);

		void SetValueTarget(ValueTarget* target) { mValueTarget = target; }
		ValueTarget* GetValueTarget() const { return mValueTarget; }

		void StartDrag(DragItem item, std::string_view text);
		const DragItem& GetDragItem() const { return mDragItem; }
		void DropFiles(std::vector<std::filesystem::path> files, Vec2 at);

		void Say(std::string text);
		// for slow jobs. Text is visible first, the job runs before the next frame's input
		void SayThen(std::string text, std::function<void()> job);
		void Report(const Status& status);
		struct Notice {
			std::string text;
			bool error = false;
		};
		const Notice& GetNotice() const { return mNotice; }

		void OpenEditor(DeviceID device);
		void ShowAutomation(const ParamRef& param);
		f64 GetStep();
		void OpenMenu(const Life& life, Vec2 anchor, std::vector<ui::Widgets::MenuItem> items);
		void OpenMenu(const Life& life, std::vector<ui::Widgets::MenuItem> items) { OpenMenu(life, mKit.GetContext().GetPointerPosition(), std::move(items)); }
	private:
		struct KeyInput {
			KeyPress press;
			bool down = false;
			bool repeated = false;
			bool plugin = false;
		};
		struct SlowJob {
			std::string text;
			std::function<void()> run;
		};
		static Session::Settings MakeSettings();
		void RunSlowJobs();
		void TakeKeys(std::vector<KeyInput>& keys);
		bool TakeKey(const KeyInput& key);
		bool PressKey(const KeyPress& press, bool repeated);
		void UpdateControl();
		bool RunFromOutside(Command command);
		void SavePreferences();
		bool CanRecord();
		void TapTempo();
		CommandTarget* GetTarget() const { return mTargets[(usize)mWorkspace.area]; }

		Kit mKit;
		Entry mEntry{mKit};
		Handle<Window> mWindow;
		Preferences mPreferences;
		Session mSession;
		Workspace mWorkspace;
		LiveInput mLive;
		ProjectFlow mFlow;
		ControlCommands mControlCommands{mSession, {[this](Command command) { return CanRun(command); }, [this](Command command) { return RunFromOutside(command); }, [this](Command command) { return IsOn(command); }}};
		ControlServer mControl;
		bool mKeepControl = false;
		bool mControlTried = false;

		std::array<CommandTarget*, (usize)Area::Library + 1> mTargets{};
		CommandTarget* mShell = nullptr;
		ValueTarget* mValueTarget = nullptr;
		std::vector<std::function<void()>> mLater;
		std::vector<SlowJob> mSlowJobs;
		bool mInSystemLoop = false;
		std::vector<KeyInput> mKeys;
		std::vector<KeyInput> mKeysAfterClick;
		DragItem mDragItem;
		TempoMap mTempo;
		u32 mTempoRevision = 0;
		Ref<Project> mTempoSource;

		f64 mSeconds = 0.0;
		bool mFocused = false;
		Preferences mSaved;
		f64 mSaveAt = 0.0;
		Notice mNotice;
		f64 mNoticeUntil = 0.0;
		std::vector<f64> mTaps;
	};
}
