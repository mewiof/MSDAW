#include "App/ProjectFlow.h"

#include "App/Studio.h"
#include "Base/Text.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <format>

namespace daw {
	namespace {
		const std::vector<FileDialog::Filter> kProjects = {{"MSDAW projects", "*.msdaw"}, {"All files", "*.*"}};

		std::tm ToLocal(std::chrono::system_clock::time_point time) {
			const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
			return *std::localtime(&seconds);
		}

		std::string Describe(std::filesystem::file_time_type time) {
			static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
			const std::tm local = ToLocal(std::chrono::time_point_cast<std::chrono::system_clock::duration>(std::chrono::file_clock::to_sys(time)));
			const std::tm now = ToLocal(std::chrono::system_clock::now());
			const std::string clock = std::format("{}:{:02}", local.tm_hour, local.tm_min);
			if (local.tm_year == now.tm_year && local.tm_yday == now.tm_yday)
				return clock + " today";
			return std::format("{} {}, {}", kMonths[local.tm_mon], local.tm_mday, clock);
		}
	}

	ProjectFlow::ProjectFlow(Studio& studio) : mStudio(studio), mDialog(studio.GetKit()) {}

	void ProjectFlow::Start(const std::filesystem::path& project) {
		if (!project.empty())
			Load(project);
		mCopies = mStudio.GetSession().GetRecovery().Find();
		std::ranges::reverse(mCopies);
	}

	void ProjectFlow::Update() {
		mStudio.Report(mFiles.Update());
		if (!mCopies.empty() && !IsBusy())
			OfferRecovery();

		const Document& document = mStudio.GetDocument();
		std::string title = std::format("{}{} - MSDAW", document.GetName(), mStudio.GetSession().IsModified() ? "*" : "");
		if (title != mTitle && mStudio.GetWindow().IsValid()) {
			mTitle = std::move(title);
			mStudio.GetWindow()->SetTitle(mTitle);
		}
	}

	void ProjectFlow::Ask(std::function<void()> next) {
		if (mStudio.GetDocument().IsSaving()) {
			mStudio.GetSession().GetDisk().Run([] { return true; }, [this, next = std::move(next)](bool) { Ask(next); });
			return;
		}
		if (!mStudio.GetSession().IsModified()) {
			next();
			return;
		}
		mDialog.Open("Unsaved Changes", 420.0f);
		mDialog.AddText(std::format("Save changes to \"{}\"?", mStudio.GetDocument().GetName()));
		mDialog.AddButton("Save", [this, next] { Write(mStudio.GetDocument().GetPath(), next); }, true);
		mDialog.AddButton("Don't Save", [this, next] {
			mStudio.GetSession().GetRecovery().Forget();
			next();
		});
		mDialog.AddButton("Cancel", {});
	}

	void ProjectFlow::New() {
		Ask([this] { mStudio.SayThen("Starting a new project", [this] { mStudio.GetSession().New(); }); });
	}

	void ProjectFlow::Open() {
		Ask([this] {
			const Preferences& preferences = mStudio.GetPreferences();
			FileDialog::Settings settings;
			settings.title = "Open Project";
			settings.filters = kProjects;
			if (!preferences.recentProjects.empty())
				settings.folder = TextPath(preferences.recentProjects.front()).parent_path();
			mFiles.Open(mStudio.GetNativeWindow(), std::move(settings), [this](const std::filesystem::path& path) { LoadNext(path); });
		});
	}

	void ProjectFlow::Open(const std::filesystem::path& path) {
		Ask([this, path] { LoadNext(path); });
	}

	void ProjectFlow::LoadNext(const std::filesystem::path& path) {
		mStudio.SayThen(std::format("Opening {}", PathText(path)), [this, path] { Load(path); });
	}

	void ProjectFlow::Load(const std::filesystem::path& path) {
		std::vector<std::string> warnings;
		if (const Status status = mStudio.GetSession().Open(path, warnings); !status) {
			mStudio.Report(status);
			if (!std::filesystem::exists(path))
				mStudio.GetPreferences().RemoveRecent(PathText(path));
			return;
		}
		mStudio.GetPreferences().AddRecent(path);
		ShowWarnings("Opened with Warnings", warnings);
	}

	void ProjectFlow::Save() {
		Write(mStudio.GetDocument().GetPath(), {});
	}

	void ProjectFlow::SaveAs() {
		AskForName({});
	}

	void ProjectFlow::Write(const std::filesystem::path& path, std::function<void()> next) {
		if (path.empty()) {
			AskForName(std::move(next));
			return;
		}
		const std::string text = std::format("Saving {}", PathText(path));
		mStudio.SayThen(text, [this, path, text, next = std::move(next)] {
			mStudio.Say(text);
			mStudio.GetSession().SaveInBackground(path, [this, path, next](const Status& status) {
				if (!status) {
					mStudio.Report(status);
					return;
				}
				mStudio.GetPreferences().AddRecent(path);
				mStudio.Say(std::format("Saved {}", PathText(path)));
				if (next)
					next();
			});
		});
	}

	void ProjectFlow::AskForName(std::function<void()> next) {
		const Document& document = mStudio.GetDocument();
		FileDialog::Settings settings;
		settings.kind = FileDialog::Kind::Save;
		settings.title = "Save Project As";
		settings.filters = kProjects;
		settings.name = document.GetName();
		settings.extension = "msdaw";
		settings.folder = document.GetPath().parent_path();
		mFiles.Open(mStudio.GetNativeWindow(), std::move(settings), [this, next = std::move(next)](const std::filesystem::path& path) { Write(path, next); });
	}

	void ProjectFlow::Exit() {
		Ask([] { Application::Quit(); });
	}

	void ProjectFlow::OfferRecovery() {
		const Recovery::Copy copy = mCopies.back();
		mCopies.pop_back();
		mDialog.Open("Recover Unsaved Work", 460.0f);
		mDialog.AddText(std::format("\"{}\" has unsaved work from {}. Restore it?", copy.name, Describe(copy.time)));
		mDialog.AddButton(
			"Restore", [this, copy] {
				Ask([this, copy] {
					mCopies.clear();
					mStudio.SayThen(std::format("Restoring {}", copy.name), [this, copy] {
						std::vector<std::string> warnings;
						mStudio.Report(mStudio.GetSession().Restore(copy, warnings));
						ShowWarnings("Restored with Warnings", warnings);
					});
				});
			},
			true);
		mDialog.AddButton("Later", {});
		mDialog.AddButton("Discard", [copy] { Recovery::Discard(copy); });
	}

	void ProjectFlow::ShowWarnings(std::string_view title, const std::vector<std::string>& warnings) {
		if (warnings.empty())
			return;
		mDialog.Open(title, 520.0f);
		constexpr usize kMost = 12;
		for (usize i = 0; i < std::min(warnings.size(), kMost); ++i)
			mDialog.AddText(warnings[i]);
		if (warnings.size() > kMost)
			mDialog.AddText(std::format("+ {} more", warnings.size() - kMost));
		mDialog.AddButton("Close", {}, true);
	}
}
