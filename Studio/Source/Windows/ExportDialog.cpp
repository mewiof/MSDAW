#include "Windows/ExportDialog.h"

#include "App/Explorer.h"
#include "Base/Text.h"
#include "Time/Grid.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr u32 kRates[] = {0, 44100, 48000, 88200, 96000, 192000};
		constexpr f64 kLongestTail = 30.0;
	}

	std::unique_ptr<ChoiceBox> ExportDialog::AddChoice(ElementHandle body, std::string_view name, std::vector<std::string> choices, std::function<u32()> get, std::function<void(u32)> set, ElementHandle* rest) {
		const ElementHandle row = mKit.Box(body, "form-row");
		mKit.Label(row, name, "form-label");
		std::unique_ptr<ChoiceBox> box = std::make_unique<ChoiceBox>(mStudio, row, std::make_unique<NumberSource>(MakeChoice(std::string(name), std::move(choices)), [get] { return (f64)get(); }, [set](f64 value, const Gesture&) { set((u32)value); }), "value-box form-control");
		if (rest)
			*rest = mKit.Label(row, "", "caption form-rest");
		return box;
	}

	std::filesystem::path ExportDialog::MakePath() const {
		std::error_code error;
		std::filesystem::path folder = TextPath(mPreferences.exportFolder);
		if (folder.empty() || !std::filesystem::is_directory(folder, error))
			folder = mDocument.GetPath().parent_path();
		if (folder.empty())
			folder = GetMusicFolder();
		const std::string name = UniqueName(mDocument.GetName(), [&](const std::string& candidate) { return std::filesystem::exists(folder / TextPath(candidate + ".wav"), error); });
		return folder / TextPath(name + ".wav");
	}

	void ExportDialog::Open() {
		if (!CanOpen())
			return;
		mRange = screen::GuessExportRange(mDocument.view);
		mPath = MakePath();
		const ElementHandle body = mDialog.Open("Export Audio", 440.0f);
		Form& form = mForm.emplace();
		form.range = AddChoice(body, "Range", {"Song", "Loop", "Selected time"}, [this] { return (u32)mRange; }, [this](u32 choice) { mRange = (ExportRange)choice; }, &form.span);
		form.format = AddChoice(body, "Format", {"WAV, 16-bit", "WAV, 24-bit", "WAV, 32-bit float"}, [this] { return mPreferences.exportFormat; }, [this](u32 choice) { mPreferences.exportFormat = choice; });
		std::vector<std::string> rates = {std::format("{:g} kHz (current)", mEngine.GetSampleRate() / 1000.0)};
		for (const u32 rate : kRates) {
			if (rate)
				rates.push_back(std::format("{:g} kHz", rate / 1000.0));
		}
		const auto getRate = [this] {
			const auto found = std::ranges::find(kRates, mPreferences.exportRate);
			return found != std::end(kRates) ? (u32)(found - std::begin(kRates)) : 0u;
		};
		form.rate = AddChoice(body, "Sample rate", std::move(rates), getRate, [this](u32 choice) { mPreferences.exportRate = kRates[choice]; });
		form.tail = std::make_unique<CheckBox>(mKit, body, "Include the tail after the end", [this] { return mPreferences.exportTail; }, [this](bool on) { mPreferences.exportTail = on; });
		form.dither = std::make_unique<CheckBox>(mKit, body, "Dither", [this] { return mPreferences.exportDither; }, [this](bool on) { mPreferences.exportDither = on; });
		GetContext().SetTooltip(form.dither->GetElement(), "Mask the rounding to 16-bit with noise");
		const ElementHandle row = mKit.Box(body, "form-row");
		mKit.Label(row, "File", "form-label");
		form.name = mKit.Label(row, "", "label fill form-path");
		mKit.Button(row, "Browse...", [this] { Browse(); }, "button small-button clip-last");
		form.folder = mKit.Label(body, "", "form-note");
		mDialog.AddButton("Export", [this] { Start(); }, true);
		mDialog.AddButton("Cancel", {});
	}

	void ExportDialog::Browse() {
		if (mFiles.IsOpen())
			return;
		FileDialog::Settings settings;
		settings.kind = FileDialog::Kind::Save;
		settings.title = "Export Audio";
		settings.filters = {{"WAV files", "*.wav"}};
		settings.folder = mPath.parent_path();
		settings.name = PathText(mPath.stem());
		settings.extension = "wav";
		mFiles.Open(mStudio.GetNativeWindow(), std::move(settings), [this](const std::filesystem::path& picked) {
			mPath = picked;
			mPreferences.exportFolder = PathText(picked.parent_path());
		});
	}

	void ExportDialog::UpdateForm() {
		const BeatSpan span = screen::GetExportSpan(mDocument.Get(), mDocument.view, mRange);
		const TempoMap& tempo = mStudio.GetTempo();
		mKit.SetText(mForm->span, span.IsEmpty() ? "Empty" : std::format("{} to {}, {}", grid::FormatPosition(span.start, mDocument.Get().signature), grid::FormatPosition(span.end, mDocument.Get().signature), grid::FormatTime(tempo.GetSeconds(span.end) - tempo.GetSeconds(span.start))));
		mForm->dither->SetEnabled(mPreferences.exportFormat == (u32)WaveFormat::PCM16);
		mKit.SetText(mForm->name, PathText(mPath.filename()));
		mKit.SetText(mForm->folder, PathText(mPath.parent_path()));
	}

	void ExportDialog::Start() {
		const BeatSpan span = screen::GetExportSpan(mDocument.Get(), mDocument.view, mRange);
		if (span.IsEmpty()) {
			mStudio.Report(Status::Error("Nothing to export"));
			return;
		}
		Exporter::Settings settings;
		settings.path = mPath;
		settings.format = (WaveFormat)mPreferences.exportFormat;
		settings.dither = mPreferences.exportDither;
		settings.start = span.start;
		settings.end = span.end;
		settings.tail = mPreferences.exportTail ? kLongestTail : 0.0;
		settings.sampleRate = mPreferences.exportRate;
		ShowProgress(settings.path);
		mStudio.SayThen("Rendering", [this, settings] {
			const Status status = mSession.StartExport(settings);
			mAsked = status.ok;
			if (!status)
				HideProgress();
			mStudio.Report(status);
		});
	}

	void ExportDialog::HideProgress() {
		mProgress.reset();
		mDialog.Close();
	}

	void ExportDialog::ShowProgress(const std::filesystem::path& path) {
		mForm.reset();
		const ElementHandle body = mDialog.Open("Rendering", 380.0f, [this] { mSession.CancelExport(); });
		mDialog.AddText(PathText(path.filename()));
		mProgress = std::make_unique<ProgressBar>(mKit, body);
		mLeft = mKit.Label(body, "Loading plugins + files", "caption");
		mDialog.AddButton("Cancel", [this] { mSession.CancelExport(); });
		mBegan = mStudio.GetSeconds();
	}

	void ExportDialog::Update() {
		mStudio.Report(mFiles.Update());
		if (mForm && !mDialog.IsOpen())
			mForm.reset();
		if (mForm)
			UpdateForm();
		if (mSession.IsExporting() && !mProgress)
			ShowProgress(mEngine.GetExport()->GetSettings().path);
		// closed = canceled, but not done yet
		if (mSession.IsExporting() && mDialog.IsOpen()) {
			const f32 progress = mSession.GetExportProgress();
			mProgress->SetPosition(progress);
			if (progress <= 0.0f)
				mBegan = mStudio.GetSeconds();
			const f64 passed = mStudio.GetSeconds() - mBegan;
			std::string left = std::format("{:.0f} %", progress * 100.0f);
			if (progress > 0.02f && passed > 1.0) {
				const std::string time = grid::FormatTime(std::ceil(passed / progress * (1.0f - progress)));
				left += std::format(", {} left", time.substr(0, time.find('.')));
			}
			mKit.SetText(mLeft, left);
		}
		if (const std::optional<Session::ExportResult> result = mSession.TakeExportResult()) {
			HideProgress();
			ShowResult(*result);
		}
	}

	void ExportDialog::ShowResult(const Session::ExportResult& result) {
		if (!result.status) {
			if (result.status.message.empty())
				mStudio.Say("Export canceled (no file written)");
			else
				mStudio.Report(result.status);
			mAsked = false;
			return;
		}
		if (result.track) {
			mWorkspace.SelectTrack(result.track);
			mWorkspace.reveal = result.track;
			mStudio.Say(std::format("Rendered {}", PathText(result.path.stem())));
			return;
		}
		if (!std::exchange(mAsked, false)) {
			mStudio.Say(std::format("Exported {}", PathText(result.path)));
			return;
		}
		const f64 peak = result.peak > 0.0f ? 20.0 * std::log10((f64)result.peak) : -INFINITY;
		mDialog.Open("Exported", 440.0f);
		mDialog.AddText(PathText(result.path));
		std::string facts = grid::FormatTime(result.seconds) + " long";
		if (result.peak > 0.0f)
			facts += std::format(", peak {:+.1f} dB", peak);
		else
			facts += ", silent";
		if (result.loudness > dsp::kNoLoudness)
			facts += std::format(", {:.1f} LUFS", result.loudness);
		mDialog.AddText(facts);
		if (result.peak > 1.0f && mPreferences.exportFormat != (u32)WaveFormat::Float32)
			mDialog.AddText(std::format("Clipped by {:.1f} dB. Turn the master down (or export 32-bit float).", peak));
		mDialog.AddSideButton("Show File", [path = result.path] { ShowInExplorer(path); });
		mDialog.AddButton("Close", {}, true);
	}
}
