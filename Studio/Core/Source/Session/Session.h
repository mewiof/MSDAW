#pragma once

#include "Base/Background.h"
#include "Engine/AudioEngine.h"
#include "Host/PluginCatalog.h"
#include "Host/PluginHost.h"
#include "Host/PluginScanner.h"
#include "Library/FileSearch.h"
#include "Media/SampleStore.h"
#include "Session/Controls.h"
#include "Session/Document.h"
#include "Session/FileImport.h"
#include "Session/FilePreview.h"
#include "Session/Mapper.h"
#include "Session/Readouts.h"
#include "Session/LoadGuard.h"
#include "Session/PluginEdits.h"
#include "Session/Recorder.h"
#include "Session/Recovery.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace daw {
	class Session {
	public:
		struct Settings {
			std::filesystem::path dataFolder;
			std::filesystem::path scanWorker;
			std::optional<u32> helpers;
			bool offline = false;
		};

		explicit Session(Settings settings);
		~Session();
		Session(const Session&) = delete;
		Session& operator=(const Session&) = delete;

		Document& GetDocument() { return mDocument; }
		AudioEngine& GetEngine() { return mEngine; }
		PluginHost& GetPlugins() { return mPlugins; }
		PluginEdits& GetPluginEdits() { return mPluginEdits; }
		Controls& GetControls() { return mControls; }
		Mapper& GetMapper() { return mMapper; }
		const Readouts& GetReadouts() const { return mReadouts; }
		SampleStore& GetSamples() { return mSamples; }
		Background& GetBackground() { return mBackground; }
		// 1 thread (files are written in order)
		Background& GetDisk() { return mDisk; }
		const PluginCatalog& GetCatalog() const { return mCatalog; }
		const PluginScanner& GetScanner() const { return mScanner; }
		Recovery& GetRecovery() { return mRecovery; }

		void Update(f64 seconds);
		// in the interface (a plugin's gesture can be ended anytime)
		bool IsDragging() const { return mDocument.GetDragOwner() && mDocument.GetDragOwner() != &mPluginEdits; }

		void New();
		Status Open(const std::filesystem::path& path, std::vector<std::string>& warnings);
		Status Save(const std::filesystem::path& path);
		void SaveInBackground(const std::filesystem::path& path, std::function<void(const Status&)> onDone);
		void WaitForDisk() { mDisk.Drain(); }
		Status Restore(const Recovery::Copy& copy, std::vector<std::string>& warnings);
		void LoadEverything();
		void Capture();

		void Play();
		void Pause();
		void TogglePlay();
		void Stop();
		void SetMarker(f64 beat);

		void Record(const LiveEvent& event) { mRecorder.Add(event); }
		Status StartRecording(TrackID track);
		ClipID StopRecording() { return mRecorder.Stop(); }
		const Recorder& GetRecorder() const { return mRecorder; }
		bool IsModified() const { return mDocument.IsModified() || mRecorder.HasNotes(); }

		FileImport& GetImport() { return mImport; }
		FilePreview& GetPreview() { return mPreview; }
		bool IsReadingFiles();
		std::vector<std::string> GetMissingFiles();
		void RelinkFiles(const std::vector<MovedFile>& files);

		struct EditorSettings {
			void* owner = nullptr;
			bool native = true;
			std::function<void(const EditorKey&)> onKey;
		};
		void SetEditorSettings(EditorSettings settings) { mEditorSettings = std::move(settings); }
		Status OpenEditor(DeviceID device);
		void CloseEditor(DeviceID device);
		void RetryPlugin(DeviceID device);
		void Scan(std::vector<std::filesystem::path> folders, PluginScanner::Depth depth);
		void CancelScan() { mScanner.Cancel(); }

		static constexpr f64 kExportTailBeats = 4.0;
		Status StartExport(Exporter::Settings settings);
		Status StartRender(TrackID track, f64 start, f64 end);
		bool IsExporting() const { return mEngine.GetExport() != nullptr; }
		f32 GetExportProgress() const { return mEngine.GetExport() ? mEngine.GetExport()->GetProgress() : 0.0f; }
		void CancelExport();
		struct ExportResult {
			Status status;
			std::filesystem::path path;
			f32 peak = 0.0f;
			f32 loudness = dsp::kNoLoudness;
			f64 seconds = 0.0;
			TrackID track;
		};
		std::optional<ExportResult> TakeExportResult() { return std::exchange(mExportResult, std::nullopt); }
		const std::optional<ExportResult>& GetLastExport() const { return mLastExport; }
	private:
		PlanCompiler::Sources MakeSources();
		PluginHost::Hooks MakeHooks();
		std::filesystem::path GetCatalogPath() const { return mSettings.dataFolder / "Plugins.json"; }
		std::filesystem::path MakeRenderPath(const std::string& name) const;
		void ShowValues();
		void UpdateFileLengths();
		void ResolveWaitingCurves();
		void FinishExport();
		void DropExport();
		std::function<Status()> BeginSave(const std::filesystem::path& path);
		void WaitForSaves();
		void OnOpened();

		Settings mSettings;
		EditorSettings mEditorSettings;
		f64 mSeconds = 0.0;
		Ref<Project> mLastVersion;
		f64 mChanged = 0.0;

		// order matters (destroyed in reverse)
		Background mBackground;
		Background mDisk{1};
		std::optional<LoadGuard> mGuard;
		Document mDocument;
		PluginCatalog mCatalog;
		PluginScanner mScanner;
		SampleStore mSamples{mBackground};
		PluginHost mPlugins;
		AudioEngine mEngine;
		PluginEdits mPluginEdits{mDocument, mPlugins, mEngine};
		Controls mControls{mDocument, mPlugins, mEngine, mPluginEdits};
		Mapper mMapper{mDocument, mControls};
		Recorder mRecorder{mDocument, mEngine};
		Recovery mRecovery;
		FileImport mImport{mDocument, mSamples};
		FilePreview mPreview{mBackground, mEngine};
		Readouts mReadouts{mDocument, mEngine};

		u64 mSampleRevision = 0;
		bool mCatalogChanged = false;
		bool mPluginsChanged = false;
		u64 mShown = 0;
		TrackID mRendered;
		f64 mRenderedStart = 0.0;
		std::optional<ExportResult> mExportResult;
		std::optional<ExportResult> mLastExport;
	};
}
