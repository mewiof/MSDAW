#include "Session/Session.h"

#include "Base/Log.h"
#include "Base/Text.h"
#include "Devices/DeviceTypes.h"
#include "Edit/ClipEdits.h"
#include "Edit/Clone.h"
#include "Edit/TrackEdits.h"
#include "Format/LegacyNames.h"

#include <algorithm>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace daw {
	namespace {
		constexpr f64 kRenderTailSeconds = 10.0;
		constexpr f64 kRestSeconds = 1.5;

		std::unordered_set<std::string> GetFiles(const Project& project) {
			std::unordered_set<std::string> files;
			find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
				for (const Ref<Clip>& clip : track.clips) {
					if (const AudioClip* audio = clip->GetAudio())
						files.insert(audio->path);
				}
			});
			return files;
		}
	}

	Session::Session(Settings settings) : mSettings(std::move(settings)), mPlugins(MakeHooks()), mEngine(mSettings.helpers ? AudioEngine(MakeSources(), *mSettings.helpers) : AudioEngine(MakeSources())), mRecovery(mSettings.offline ? std::filesystem::path() : mSettings.dataFolder / "Recovery", mDocument, mRecorder, mPlugins, mBackground) {
		if (!mSettings.offline)
			mGuard.emplace(mSettings.dataFolder);
		(void)mCatalog.Load(GetCatalogPath());
		mPluginEdits.onWantsEditor = [this](DeviceID device) { (void)OpenEditor(device); };
		mEngine.SetOffline(mSettings.offline);
		mPlugins.Prepare(mEngine.GetSampleRate(), mSettings.offline);
	}

	Session::~Session() {
		WaitForDisk();
		mPlugins.CloseEditors();
	}

	PlanCompiler::Sources Session::MakeSources() {
		PlanCompiler::Sources sources;
		sources.plugin = [this](const Device& device) { return mPlugins.GetProcessor(device); };
		sources.sample = [this](const std::string& path) -> Ref<Sample> {
			const SampleStore::Entry& entry = mSamples.Request(path);
			return entry.state == SampleStore::State::Ready ? entry.sample : nullptr;
		};
		sources.prepare = [this](f64 sampleRate, bool offline) { mPlugins.Prepare(sampleRate, offline); };
		return sources;
	}

	PluginHost::Hooks Session::MakeHooks() {
		PluginHost::Hooks hooks;
		hooks.locate = [this](const PluginRef& ref) { return mCatalog.Locate(ref); };
		hooks.before = [this](const PluginRef& ref) { return mGuard ? mGuard->Begin(ref.path) : Status(); };
		hooks.after = [this] {
			if (mGuard)
				mGuard->End();
		};
		return hooks;
	}

	void Session::Update(f64 seconds) {
		mSeconds = seconds;
		mBackground.Pump();
		mDisk.Pump();
		if (mSamples.GetRevision() != mSampleRevision) {
			mSampleRevision = mSamples.GetRevision();
			UpdateFileLengths();
			mEngine.Refresh();
		}
		mImport.Update();
		mCatalogChanged |= mScanner.Update(mCatalog);
		if (mCatalogChanged && !mScanner.IsRunning()) {
			mCatalogChanged = false;
			mDisk.Run([catalog = mCatalog, path = GetCatalogPath()] { return catalog.Save(path); }, [](const Status& status) {
				if (!status)
					LogWarning("couldn't save the plugin list: {}", status.message);
			});
			mPlugins.RetryMissing();
			mPluginsChanged = true;
		}

		if (mPlugins.Update(mDocument.GetRef(), seconds))
			mEngine.Refresh();
		mPluginEdits.Update(seconds);
		if (mPluginsChanged && !mPlugins.IsLoading())
			ResolveWaitingCurves();
		mControls.Update();
		mMapper.Update();
		const ProjectView& view = mDocument.view;
		mEngine.SetLoop(view.loopEnabled && view.loopEnd > view.loopStart, view.loopStart, view.loopEnd);
		mEngine.Update(mDocument.GetRef(), seconds);
		mRecorder.Update(seconds);
		mPreview.Update();
		mReadouts.Update();
		ShowValues();
		if (mEngine.GetExport() && mEngine.GetExport()->IsDone())
			FinishExport();
		mRecovery.Update(seconds, IsExporting() || mDocument.GetDragOwner() || mPlugins.IsLoading());

		if (mDocument.GetRef() != mLastVersion) {
			mLastVersion = mDocument.GetRef();
			mChanged = seconds;
		} else if (seconds - mChanged > kRestSeconds) {
			mDocument.BreakMerge();
		}
	}

	void Session::ShowValues() {
		const PlanCompiler& runtime = mEngine.GetRuntime();
		if (runtime.GetSerial() != mShown) {
			mShown = runtime.GetSerial();
			const auto show = [&](const Track& track) {
				find::ForEachDevice(track.devices, [&](const Device& device) {
					const Plugin* plugin = device.GetPlugin();
					for (usize i = 0; plugin && i < plugin->values.size(); ++i) {
						const PluginParamValue& value = plugin->values[i];
						if (!runtime.FindControl({device.id, value.key, {}}))
							mPlugins.Show(device.id, value.key, value.value);
					}
				});
			};
			find::ForEachTrack(mDocument.Get().tracks, [&](const Track& track, u32) { show(track); });
			show(*mDocument.Get().master);
		}
		runtime.VisitDriven([&](const ParamRef& param, f64 value) { mPlugins.Show({param.owner.value}, param.key, value); });
	}

	void Session::UpdateFileLengths() {
		std::unordered_map<std::string, f64> lengths;
		for (const std::string& file : GetFiles(mDocument.Get())) {
			const SampleStore::Entry& entry = mSamples.Request(file);
			if (entry.state == SampleStore::State::Ready)
				lengths[file] = entry.sample->GetSeconds();
		}
		const auto edit = [&](Draft& draft) { edits::SetFileLengths(draft, lengths); };
		Draft draft(mDocument.GetRef());
		edit(draft);
		if (draft.Finish() != mDocument.GetRef())
			mDocument.Rewrite(edit);
	}

	void Session::ResolveWaitingCurves() {
		mPluginsChanged = false;
		std::vector<TrackID> tracks;
		const auto collect = [&](const Track& track) {
			if (!track.unresolved.empty())
				tracks.push_back(track.id);
		};
		find::ForEachTrack(mDocument.Get().tracks, [&](const Track& track, u32) { collect(track); });
		collect(*mDocument.Get().master);
		if (tracks.empty())
			return;
		std::unordered_map<DeviceID, std::vector<PluginParamName>> names;
		// a missing plugin has none
		const auto getNames = [&](DeviceID device) {
			std::vector<PluginParamName>& found = names[device];
			if (const PluginInstance* instance = mPlugins.Find(device); instance && found.empty()) {
				for (const PluginParam& param : instance->GetParams())
					found.push_back({param.key, param.legacyName});
			}
			return &found;
		};
		mDocument.Rewrite([&](Draft& draft) {
			for (const TrackID track : tracks)
				ResolveCurves(draft, track, getNames);
		});
		for (const TrackID id : tracks) {
			const Track& track = *find::TrackByID(mDocument.Get(), id);
			for (const Ref<Curve>& curve : track.unresolved)
				LogWarning("automation of \"{}\" on \"{}\" waits for a missing plugin", curve->name, track.name);
		}
	}

	void Session::OnOpened() {
		if (IsExporting())
			CancelExport();
		mPluginsChanged = true;
		mRecorder.Drop();
		mMapper.Stop();
		mEngine.Clear();
		mEngine.Seek(mDocument.view.selectionStart);
		mPluginEdits.Clear();
		mPlugins.Clear();
		mSamples.Trim(GetFiles(mDocument.Get()));
		mSamples.Refresh();
	}

	void Session::WaitForSaves() {
		if (mDocument.IsSaving())
			WaitForDisk();
	}

	void Session::New() {
		WaitForSaves();
		mDocument.New();
		mRecovery.Forget();
		OnOpened();
	}

	Status Session::Open(const std::filesystem::path& path, std::vector<std::string>& warnings) {
		WaitForSaves();
		const Status status = mDocument.Open(path, warnings);
		if (status) {
			mRecovery.Forget();
			OnOpened();
		}
		return status;
	}

	Status Session::Restore(const Recovery::Copy& copy, std::vector<std::string>& warnings) {
		WaitForSaves();
		const Status status = mRecovery.Restore(copy, warnings);
		if (status)
			OnOpened();
		return status;
	}

	void Session::Capture() {
		mPluginEdits.Sync();
		mPlugins.Capture(mDocument.Get());
	}

	std::function<Status()> Session::BeginSave(const std::filesystem::path& path) {
		Capture();
		Draft draft(mDocument.GetRef());
		mRecorder.Insert(draft);
		return mDocument.BeginSave(path, edits::Freeze(draft.Finish()));
	}

	Status Session::Save(const std::filesystem::path& path) {
		WaitForSaves();
		return mDocument.EndSave(path, BeginSave(path)());
	}

	void Session::SaveInBackground(const std::filesystem::path& path, std::function<void(const Status&)> onDone) {
		mDisk.Run(BeginSave(path), [this, path, onDone = std::move(onDone)](Status status) { onDone(mDocument.EndSave(path, std::move(status))); });
	}

	void Session::LoadEverything() {
		mPlugins.LoadAll(mDocument.GetRef());
		mPluginEdits.Update(mSeconds);
		ResolveWaitingCurves();
		for (const std::string& file : GetFiles(mDocument.Get()))
			(void)mSamples.Load(file);
		mEngine.Refresh();
		mEngine.Update(mDocument.GetRef(), mSeconds);
	}

	void Session::Play() {
		mEngine.Play(mDocument.view.selectionStart);
	}

	void Session::Pause() {
		StopRecording();
		mEngine.Stop(mDocument.view.selectionStart);
	}

	void Session::TogglePlay() {
		if (mEngine.IsPlaying())
			Pause();
		else
			Play();
	}

	void Session::Stop() {
		StopRecording();
		if (!mEngine.IsPlaying())
			mPlugins.Silence();
		mEngine.Stop(0.0);
	}

	void Session::SetMarker(f64 beat) {
		mDocument.view.selectionStart = beat;
		mDocument.view.selectionEnd = beat;
		if (!mEngine.IsPlaying())
			mEngine.Seek(beat);
	}

	Status Session::StartRecording(TrackID target) {
		const Track* track = find::TrackByID(mDocument.Get(), target);
		if (!track || !edits::AcceptsClips(*track))
			return Status::Error("can't record on a group. Select a track");
		if (IsExporting())
			return Status::Error("wait until the export is done");
		StopRecording();
		if (!mEngine.IsPlaying())
			Play();
		mRecorder.Start(target, mEngine.GetBeat());
		return {};
	}

	bool Session::IsReadingFiles() {
		return std::ranges::any_of(GetFiles(mDocument.Get()), [&](const std::string& file) { return mSamples.Request(file).state == SampleStore::State::Loading; });
	}

	std::vector<std::string> Session::GetMissingFiles() {
		std::vector<std::string> missing;
		for (const std::string& file : GetFiles(mDocument.Get())) {
			if (mSamples.Request(file).state == SampleStore::State::Missing)
				missing.push_back(file);
		}
		std::sort(missing.begin(), missing.end());
		return missing;
	}

	void Session::RelinkFiles(const std::vector<MovedFile>& files) {
		if (files.empty())
			return;
		mDocument.Apply(files.size() > 1 ? "Replace Files" : "Replace File", [&](Draft& draft) {
			std::vector<std::pair<ClipID, std::string>> changes;
			find::ForEachTrack(draft.Get().tracks, [&](const Track& track, u32) {
				for (const Ref<Clip>& clip : track.clips) {
					const auto file = clip->GetAudio() ? std::ranges::find(files, clip->GetAudio()->path, &MovedFile::from) : files.end();
					if (file != files.end())
						changes.emplace_back(clip->id, PathText(file->to));
				}
			});
			for (const auto& [clip, path] : changes) {
				const SampleStore::Entry& entry = mSamples.Request(path);
				AudioClip& audio = *draft.EditClip(clip)->GetAudio();
				audio.path = path;
				audio.fileLength = entry.state == SampleStore::State::Ready ? entry.sample->GetSeconds() : 0.0;
			}
		});
	}

	Status Session::OpenEditor(DeviceID device) {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), device);
		PluginInstance* instance = mPlugins.Find(device);
		if (!place || !place.device->GetPlugin())
			return Status::Error("not a plugin");
		if (!instance)
			return Status::Error(mPlugins.GetState(device) == PluginHost::State::Waiting ? "the plugin is still loading" : mPlugins.GetError(device));
		EditorOptions options;
		options.title = std::format("{} ({})", GetDeviceTitle(*place.device), place.track->name);
		options.owner = mEditorSettings.owner;
		options.onKey = mEditorSettings.onKey;
		const EditorScaling scaling = place.device->GetPlugin()->scaling;
		options.native = scaling == EditorScaling::Default ? mEditorSettings.native : scaling == EditorScaling::Native;
		return instance->OpenEditor(std::move(options));
	}

	void Session::CloseEditor(DeviceID device) {
		if (PluginInstance* instance = mPlugins.Find(device))
			instance->CloseEditor();
	}

	void Session::RetryPlugin(DeviceID device) {
		if (mGuard)
			mGuard->Trust(mPlugins.GetPath(device));
		mPlugins.Retry(device);
		mPluginsChanged = true;
	}

	void Session::Scan(std::vector<std::filesystem::path> folders, PluginScanner::Depth depth) {
		if (mSettings.scanWorker.empty())
			return;
		PluginScanner::Settings settings;
		settings.folders = std::move(folders);
		settings.worker = mSettings.scanWorker;
		settings.depth = depth;
		mScanner.Start(mCatalog, std::move(settings));
	}

	Status Session::StartExport(Exporter::Settings settings) {
		if (IsExporting())
			return Status::Error("another export is running");
		StopRecording();
		mRendered = {};
		LoadEverything();
		mEngine.StartExport(std::move(settings));
		return {};
	}

	std::filesystem::path Session::MakeRenderPath(const std::string& name) const {
		std::string safe = name;
		std::erase_if(safe, [](char character) { return (u8)character < 32 || std::string_view("<>:\"/\\|?*.").find(character) != std::string_view::npos; });
		safe = std::string(Trim(safe));
		const std::filesystem::path& project = mDocument.GetPath();
		const std::filesystem::path folder = (project.empty() ? mSettings.dataFolder : project.parent_path()) / "Rendered";
		const std::string file = UniqueName((safe.empty() ? "Track" : safe) + " Render", [&](const std::string& candidate) {
			std::error_code error;
			return std::filesystem::exists(folder / TextPath(candidate + ".wav"), error);
		});
		return folder / TextPath(file + ".wav");
	}

	Status Session::StartRender(TrackID track, f64 start, f64 end) {
		const Track* source = find::TrackByID(mDocument.Get(), track);
		if (!source || end <= start)
			return Status::Error("nothing to render");
		if (IsExporting())
			return Status::Error("another export is running");
		StopRecording();
		Exporter::Settings settings;
		settings.path = MakeRenderPath(source->name);
		std::error_code error;
		std::filesystem::create_directories(settings.path.parent_path(), error);
		if (error)
			return Status::Error(std::format("couldn't create the folder {}", PathText(settings.path.parent_path())));
		settings.format = WaveFormat::Float32;
		settings.start = start;
		settings.end = end;
		settings.tail = kRenderTailSeconds;
		LoadEverything();
		mRendered = track;
		mRenderedStart = start;
		mEngine.StartExport(std::move(settings), track);
		return {};
	}

	void Session::CancelExport() {
		if (!IsExporting())
			return;
		mEngine.GetExport()->Cancel();
		FinishExport();
	}

	void Session::FinishExport() {
		ExportResult result;
		result.path = mEngine.GetExport()->GetSettings().path;
		if (mEngine.GetExport()->IsDone()) {
			result.peak = mEngine.GetExport()->GetPeak();
			result.loudness = mEngine.GetExport()->GetLoudness();
			result.seconds = mEngine.GetExport()->GetSeconds();
		}
		result.status = mEngine.FinishExport();
		const TrackID source = std::exchange(mRendered, {});
		if (source && result.status) {
			const SampleStore::Entry& entry = mSamples.Load(PathText(result.path));
			if (entry.state == SampleStore::State::Ready) {
				AudioClip audio;
				audio.path = PathText(result.path);
				audio.length = entry.sample->GetSeconds();
				audio.fileLength = audio.length;
				const std::string name = PathText(result.path.stem());
				result.track = mDocument.Apply("Render to New Track", [&](Draft& draft) {
					const Track* track = find::TrackByID(draft.Get(), source);
					const std::optional<Color> color = track ? std::optional(track->color) : std::nullopt;
					const TrackID added = edits::AddTrack(draft, track && !track->IsMaster() ? source : TrackID(), name);
					if (color)
						draft.EditTrack(added)->color = *color;
					edits::AddAudioClip(draft, added, mRenderedStart, audio, name);
					return added;
				});
			} else {
				result.status = Status::Error(entry.error);
			}
		}
		mLastExport = result;
		mExportResult = std::move(result);
	}
}
