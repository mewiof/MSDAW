#include "App/Studio.h"

#include "App/Keys.h"
#include "Base/File.h"
#include "Base/Log.h"
#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Edit/TrackEdits.h"

#include <chrono>
#include <cmath>
#include <format>
#include <numeric>

namespace daw {
	namespace {
		constexpr f64 kNoticeSeconds = 8.0;

		f64 GetSteadySeconds() {
			return std::chrono::duration<f64>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		Preferences LoadPreferences() {
			Preferences preferences;
			preferences.Load(GetAppFolder());
			return preferences;
		}
	}

	Session::Settings Studio::MakeSettings() {
		Session::Settings settings;
		settings.dataFolder = GetAppFolder();
#ifdef MSDAW_CONSOLE
		settings.scanWorker = MSDAW_CONSOLE;
#else
		settings.scanWorker = TextPath(FileSystem::GetExecutablePath().GetDirectory()) / MSDAW_CONSOLE_NAME;
#endif
		return settings;
	}

	Studio::Studio(ui::Context& context, Handle<Window> window) : mKit(context), mWindow(window), mPreferences(LoadPreferences()), mSession(MakeSettings()), mLive(mSession, mPreferences), mFlow(*this), mSaved(mPreferences) {
		mSeconds = GetSteadySeconds();
	}

	Studio::~Studio() {
		SavePreferences();
		mSession.WaitForDisk();
	}

	void Studio::HandleClicks() {
		mKit.Update();
		mEntry.Update();
		for (const std::function<void()>& action : std::exchange(mLater, {}))
			action();
		if (!mKeysAfterClick.empty()) {
			onRefresh();
			TakeKeys(mKeysAfterClick);
		}
	}

	void Studio::Update() {
		UpdateControl();

		const Track* track = find::TrackByID(GetProject(), mWorkspace.GetTrack(GetProject()));
		mLive.Update(track && (find::HasInstrument(track->devices) || mSession.GetPlugins().TakesNotes(track->devices)) ? track->id : TrackID());

		mSession.SetEditorSettings({GetNativeWindow(), mPreferences.nativeEditors, [this](const EditorKey& key) { mKeys.push_back({{GetKeyName(key.code), key.ctrl, key.shift, key.alt}, key.down, false, true}); }});
		mSession.GetEngine().SetMetronome(mPreferences.metronome);
		mSession.GetEngine().SetChaseNotes(mPreferences.chaseNotes);
		mSession.Update(mSeconds);
		mFlow.Update();
		mWorkspace.Update(GetDocument());

		if (mSeconds > mNoticeUntil)
			mNotice = {};
		if (mPreferences == mSaved)
			mSaveAt = mSeconds + 1.0;
		else if (mSeconds > mSaveAt)
			SavePreferences();
	}

	void Studio::UpdateControl() {
		const bool wanted = mPreferences.controlChannel || mKeepControl;
		if (wanted && !mControl.IsRunning() && !mControlTried)
			Report(mControl.Start());
		else if (!wanted && mControl.IsRunning())
			mControl.Stop();
		mControlTried = wanted;
		// an edit would end the mouse drag
		if (!mSession.IsDragging() && !mInSystemLoop)
			mControl.Pump([this](const std::string& line) { return mControlCommands.Answer(line); });
	}

	bool Studio::RunFromOutside(Command command) {
		// earlier calls of this frame can have changed the document
		onRefresh();
		const bool can = CanRun(command);
		Run(command);
		return can;
	}

	void Studio::SavePreferences() {
		if (mPreferences == mSaved)
			return;
		mSaved = mPreferences;
		mSession.GetDisk().Run([preferences = mPreferences] { return preferences.Save(GetAppFolder()); }, [](const Status& status) {
			if (!status)
				LogWarning("couldn't save the settings: {}", status.message);
		});
	}

	void Studio::HandleKeys() {
		mSeconds = GetSteadySeconds();
		mLive.SetTime(mSeconds);
		const bool focused = mWindow.IsValid() && mWindow->IsFocused();
		if (mFocused && !focused)
			mLive.ReleaseKeys();
		mFocused = focused;

		RunSlowJobs();
		bool pressed = false;
		bool clicked = false;
		for (const InputEvent& event : Input::GetFrameEvents()) {
			pressed |= event.type == InputEventType::MouseDown;
			clicked |= event.type == InputEventType::MouseDown || event.type == InputEventType::MouseUp;
			if (event.type != InputEventType::KeyDown && event.type != InputEventType::KeyUp)
				continue;
			(clicked ? mKeysAfterClick : mKeys).push_back({MakeKeyPress(GetKeyName(event.key), event.mods), event.type == InputEventType::KeyDown, event.repeat});
		}
		TakeKeys(mKeys);
		if (pressed)
			mValueTarget = nullptr;
	}

	void Studio::RunSlowJobs() {
		if (mInSystemLoop)
			return;
		const std::vector<SlowJob> jobs = std::exchange(mSlowJobs, {});
		for (const SlowJob& job : jobs) {
			// the job can say something else
			if (mNotice.text == job.text)
				mNotice = {};
			job.run();
		}
		if (!jobs.empty())
			onRefresh();
	}

	void Studio::TakeKeys(std::vector<KeyInput>& keys) {
		for (const KeyInput& key : std::exchange(keys, {})) {
			if (TakeKey(key))
				onRefresh();
		}
	}

	bool Studio::TakeKey(const KeyInput& key) {
		if (!key.down) {
			mLive.ReleaseKey(key.press.key);
			return false;
		}
		if (!key.plugin && (mKit.GetContext().WantsKeyboard() || mKit.GetContext().GetOpenPopupCount() > 0)) {
			mLive.ReleaseKeys();
			return false;
		}
		return PressKey(key.press, key.repeated);
	}

	bool Studio::PressKey(const KeyPress& press, bool repeated) {
		if (press.key.empty())
			return false;
		const bool plain = !press.ctrl && !press.alt && !press.shift;
		if (plain && mValueTarget && ((press.key.size() == 1 && press.key.front() >= '0' && press.key.front() <= '9') || press.key == "Minus" || press.key == "Period")) {
			mValueTarget->StartTyping();
			return false;
		}
		// an edit would end the mouse drag
		const bool dragging = mSession.IsDragging();
		if (!dragging && GetTarget() && GetTarget()->PressKey(press))
			return true;
		const bool turnsClips = press.key == "D" && mWorkspace.area == Area::Arrangement && !mWorkspace.clips.IsEmpty();
		if (plain && !turnsClips && mLive.PressKey(press.key))
			return false;
		const Command command = plain && press.key == "D" ? Command::ToggleActive : commands::FindByKeys(press);
		if (command == Command::None)
			return false;
		static constexpr Command kRepeats[] = {Command::Undo, Command::Redo, Command::Duplicate};
		if (repeated && std::ranges::find(kRepeats, command) == std::end(kRepeats))
			return false;
		static constexpr Command kInDrags[] = {Command::Cancel, Command::TogglePlay, Command::PlayFromMarker, Command::ToggleFollow, Command::ToggleKeyboard};
		if (dragging && std::ranges::find(kInDrags, command) == std::end(kInDrags))
			return false;
		Run(command);
		return true;
	}

	bool Studio::CanRun(Command command) {
		if (command == Command::Cancel && mSession.GetMapper().GetDevice())
			return true;
		if ((GetTarget() && GetTarget()->CanRun(command)) || (mShell && mShell->CanRun(command)))
			return true;
		const History& history = GetDocument().GetHistory();
		switch (command) {
		case Command::Undo:
			return history.CanUndo();
		case Command::Redo:
			return history.CanRedo();
		case Command::NewProject:
		case Command::OpenProject:
		case Command::SaveProject:
		case Command::SaveProjectAs:
		case Command::Exit:
			return !mFlow.IsBusy();
		case Command::AddTrack:
		case Command::TogglePlay:
		case Command::PlayFromMarker:
		case Command::Stop:
		case Command::ToggleLoop:
		case Command::ToggleFollow:
		case Command::ToggleMetronome:
		case Command::ToggleKeyboard:
		case Command::TapTempo:
			return true;
		case Command::ToggleRecord:
			return mSession.GetRecorder().IsRecording() || CanRecord();
		case Command::LoopSelection:
			return GetDocument().view.selectionEnd > GetDocument().view.selectionStart;
		case Command::RestoreAutomation:
			return mSession.GetEngine().HasOverrides();
		case Command::ShowLastParameter:
			return (bool)mSession.GetControls().GetLastEdited().owner;
		default:
			return false;
		}
	}

	void Studio::Run(Command command) {
		if (!CanRun(command))
			return;
		if (command == Command::Cancel && mSession.GetMapper().GetDevice()) {
			mSession.GetMapper().Stop();
			return;
		}
		if (GetTarget() && GetTarget()->CanRun(command)) {
			GetTarget()->Run(command);
			return;
		}
		if (mShell && mShell->CanRun(command)) {
			mShell->Run(command);
			return;
		}
		Document& document = GetDocument();
		ProjectView& view = document.view;
		switch (command) {
		case Command::NewProject:
			mFlow.New();
			break;
		case Command::OpenProject:
			mFlow.Open();
			break;
		case Command::SaveProject:
			mFlow.Save();
			break;
		case Command::SaveProjectAs:
			mFlow.SaveAs();
			break;
		case Command::Exit:
			mFlow.Exit();
			break;
		case Command::Undo:
			document.Undo();
			break;
		case Command::Redo:
			document.Redo();
			break;
		case Command::AddTrack: {
			const TrackID track = document.Apply("Add Track", [&](Draft& draft) { return edits::AddTrack(draft, mWorkspace.tracks.GetFocus()); });
			mWorkspace.SelectTrack(track);
			mWorkspace.reveal = track;
			break;
		}
		case Command::TogglePlay:
			mSession.TogglePlay();
			break;
		case Command::PlayFromMarker:
			mSession.Play();
			break;
		case Command::Stop:
			mSession.Stop();
			break;
		case Command::ToggleRecord:
			if (mSession.GetRecorder().IsRecording()) {
				if (const ClipID clip = mSession.StopRecording())
					mWorkspace.SelectClips(GetProject(), {clip});
			} else {
				Report(mSession.StartRecording(mWorkspace.GetTrack(GetProject())));
			}
			break;
		case Command::ToggleLoop:
			view.loopEnabled = !view.loopEnabled;
			break;
		case Command::LoopSelection:
			view.loopStart = view.selectionStart;
			view.loopEnd = view.selectionEnd;
			view.loopEnabled = true;
			break;
		case Command::ToggleFollow:
			mPreferences.follow = !mPreferences.follow;
			break;
		case Command::ToggleMetronome:
			mPreferences.metronome = !mPreferences.metronome;
			break;
		case Command::ToggleKeyboard:
			mPreferences.computerKeyboard = !mPreferences.computerKeyboard;
			break;
		case Command::TapTempo:
			TapTempo();
			break;
		case Command::RestoreAutomation:
			mSession.GetEngine().ClearOverrides();
			break;
		case Command::ShowLastParameter:
			ShowAutomation(mSession.GetControls().GetLastEdited());
			break;
		default:
			break;
		}
	}

	bool Studio::IsOn(Command command) {
		switch (command) {
		case Command::TogglePlay:
			return mSession.GetEngine().IsPlaying();
		case Command::ToggleRecord:
			return mSession.GetRecorder().IsRecording();
		case Command::ToggleLoop:
			return GetDocument().view.loopEnabled;
		case Command::ToggleFollow:
			return mPreferences.follow;
		case Command::ToggleMetronome:
			return mPreferences.metronome;
		case Command::ToggleKeyboard:
			return mPreferences.computerKeyboard;
		case Command::RestoreAutomation:
			return mSession.GetEngine().HasOverrides();
		default:
			return mShell && mShell->IsOn(command);
		}
	}

	bool Studio::CanRecord() {
		const Track* track = find::TrackByID(GetProject(), mWorkspace.GetTrack(GetProject()));
		return track && edits::AcceptsClips(*track);
	}

	void Studio::TapTempo() {
		if (!mTaps.empty() && mSeconds - mTaps.back() > 2.0)
			mTaps.clear();
		mTaps.push_back(mSeconds);
		if (mTaps.size() > 9)
			mTaps.erase(mTaps.begin());
		if (mTaps.size() < 4)
			return;
		const f64 beat = (mTaps.back() - mTaps.front()) / (f64)(mTaps.size() - 1);
		const f64 bpm = std::round(60.0 / beat * 2.0) / 2.0;
		if (!mSession.GetControls().Set({GetProject().master->id, (ParamKey)MixerParam::BPM, "BPM"}, bpm, true))
			Say("BPM is controlled by automation");
	}

	ui::Widgets::MenuItem Studio::MakeItem(Command command, bool separated) {
		ui::Widgets::MenuItem item;
		item.label = commands::Get(command).label;
		if (const std::string shortcut = commands::GetShortcut(command); !shortcut.empty())
			item.shortcut = "\u2003" + shortcut;
		item.enabled = CanRun(command);
		item.checked = IsOn(command);
		item.separatorBefore = separated;
		item.onSelect = [this, command] { Run(command); };
		return item;
	}

	void Studio::OpenMenu(const Life& life, Vec2 anchor, std::vector<ui::Widgets::MenuItem> items) {
		if (items.empty())
			return;
		Defer(life, items);
		ui::Widgets::OpenMenu(mKit.GetContext(), anchor, items, UISystem::GetDefaultFont(), theme::kFontBody);
	}

	void Studio::Defer(const Life& life, std::span<ui::Widgets::MenuItem> items) {
		for (ui::Widgets::MenuItem& item : items) {
			Defer(life, item.children);
			if (item.onSelect)
				item.onSelect = [this, select = std::function<void()>(life.Guard(std::move(item.onSelect)))] { mLater.push_back(select); };
		}
	}

	void Studio::StartDrag(DragItem item, std::string_view text) {
		mDragItem = std::move(item);
		mKit.GetDrag().Start(text);
	}

	void Studio::DropFiles(std::vector<std::filesystem::path> files, Vec2 at) {
		mDragItem = {};
		mDragItem.files = std::move(files);
		// no mouse events come while another app drags
		InputEvent move;
		move.type = InputEventType::MouseMove;
		move.mousePosPx = {(i32)at.x, (i32)at.y};
		mKit.GetContext().InjectInput(move);
		mKit.Settle();
		if (!mKit.GetContext().DeliverDrop({}, at))
			Report(Status::Error("Can't drop that here"));
	}

	void Studio::Say(std::string text) {
		mNotice = {std::move(text), false};
		mNoticeUntil = mSeconds + kNoticeSeconds;
	}

	void Studio::SayThen(std::string text, std::function<void()> job) {
		Say(text);
		mSlowJobs.push_back({std::move(text), std::move(job)});
	}

	void Studio::Report(const Status& status) {
		if (status)
			return;
		LogWarning("{}", status.message);
		mNotice = {status.message, true};
		mNoticeUntil = mSeconds + kNoticeSeconds;
	}

	void Studio::OpenEditor(DeviceID device) {
		const DevicePlace place = find::DeviceByID(GetProject(), device);
		if (place)
			SayThen(std::format("Opening {}", GetDeviceTitle(*place.device)), [this, device] { Report(mSession.OpenEditor(device)); });
	}

	void Studio::ShowAutomation(const ParamRef& param) {
		const Track* track = find::TrackOfOwner(GetProject(), param.owner);
		if (!track)
			return;
		TrackView& view = GetDocument().view.tracks[track->id];
		view.automation = true;
		view.shown = param;
		mWorkspace.SelectTrack(track->id);
		mWorkspace.reveal = track->id;
	}

	const TempoMap& Studio::GetTempo() {
		const Ref<Project>& project = GetDocument().GetRef();
		if (project == mTempoSource)
			return mTempo;
		const auto curveOf = [](const Project& song) { return find::CurveByKey(song.master->curves, (ParamKey)MixerParam::BPM); };
		if (!mTempoSource || project->bpm != mTempoSource->bpm || curveOf(*project) != curveOf(*mTempoSource)) {
			mTempo = MakeTempoMap(*project);
			++mTempoRevision;
		}
		mTempoSource = project;
		return mTempo;
	}

	f64 Studio::GetStep() {
		const ProjectView& view = GetDocument().view;
		return grid::Step(view.grid, view.pixelsPerBeat, GetProject().signature);
	}
}
