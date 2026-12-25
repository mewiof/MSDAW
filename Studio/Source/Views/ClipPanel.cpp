#include "Views/ClipPanel.h"

#include "App/Explorer.h"
#include "Base/Text.h"
#include "Edit/ClipEdits.h"
#include "Library/FileBrowser.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <tuple>

namespace daw {
	ClipPanel::ClipPanel(Studio& studio, ElementHandle parent) : View(studio), mRoot(mKit.Box(parent, "clip-panel")) {
		mNothing = mKit.Label(mRoot, "Select a clip", "clip-nothing");
		mSide = mKit.Box(mRoot, "clip-side");
		const ElementHandle head = mKit.Box(mSide, "clip-head");
		mOn = IconButton(mKit, head, Icon::Power, "Turn the clip on/off (0)", [this] {
			const ClipPlace place = find::ClipByID(mDocument.Get(), mClip);
			if (!place)
				return;
			const bool on = !place.clip->enabled;
			mDocument.Apply(on ? "Turn Clip On" : "Turn Clip Off", [&](Draft& draft) { edits::SetClipsEnabled(draft, {mClip}, on); });
		}, {.size = 12.0f, .classes = "tool-button"});
		mName = mKit.Label(head, "", "label name clip-name");
		GetContext().SetHoverable(mName, true);
		GetContext().Events(mName).onDoubleClick = [this] { Rename(); };
		GetContext().SetTooltip(mName, "Double-click to rename");
		mInfo = mKit.Label(mSide, "", "clip-note");

		mTools = mKit.Box(mSide, "column");
		mLinked = mKit.Box(mTools, "clip-row");
		mLinkedText = mKit.Label(mLinked, "", "caption fill");
		mKit.Button(mLinked, "Make Unique", [this] { mDocument.Apply("Make Unique", [&](Draft& draft) { edits::MakeClipsUnique(draft, {mClip}); }); }, "button small-button clip-last");
		const ElementHandle grid = mKit.Box(mTools, "clip-row");
		mKit.Label(grid, "Grid", "caption clip-label");
		GridControl::Settings settings;
		settings.get = [this] { return mRoll->GetGrid(); };
		settings.set = [this](const GridSetting& setting) { mRoll->SetGrid(setting); };
		settings.getScale = [this] { return mRoll->GetScale(); };
		settings.number = "value-box clip-number";
		settings.slash = "caption clip-slash";
		settings.button = "button half-button";
		mGrid = std::make_unique<GridControl>(studio, grid, std::move(settings));
		const auto pair = [&](const char* first, const char* firstTip, std::function<void()> onFirst, const char* second, const char* secondTip, std::function<void()> onSecond) {
			const ElementHandle row = mKit.Box(mTools, "clip-row");
			const ElementHandle left = mKit.Button(row, first, std::move(onFirst), "button half-button");
			const ElementHandle right = mKit.Button(row, second, std::move(onSecond), "button half-button");
			GetContext().SetTooltip(left, firstTip);
			GetContext().SetTooltip(right, secondTip);
			return std::pair(left, right);
		};
		std::tie(mDraw, mHear) = pair("Draw", "Draw notes (B). Drag to set length, right-click to delete", [this] { mRoll->Run(Command::DrawNotes); }, "Hear", "Play clicked/moved notes", [this] { mPreferences.hearNotes = !mPreferences.hearNotes; });
		std::tie(mVelocities, mMap) = pair("Velocity", "Show velocities below the grid", [this] { mPreferences.showVelocities = !mPreferences.showVelocities; }, "Map", "Show an overview in the corner", [this] { mPreferences.showNoteMap = !mPreferences.showNoteMap; });
		pair("Quantize", "Quantize selected notes (or all) (Ctrl+U)", [this] { mRoll->Run(Command::Quantize); }, "Legato", "Extend notes to the next one (Ctrl+J)", [this] { mRoll->Run(Command::Legato); });
		mChips = mKit.Scroller(mTools, "clip-chips");

		mFileTools = mKit.Box(mSide, "clip-row");
		mPlay = IconButton(mKit, mFileTools, Icon::Speaker, "Preview the file", [this] {
			const ClipPlace place = find::ClipByID(mDocument.Get(), mClip);
			const std::filesystem::path file = TextPath(place.clip->GetAudio()->path);
			if (mSession.GetPreview().GetFile() == file)
				mSession.GetPreview().Stop();
			else
				mSession.GetPreview().Play(file);
		}, {.size = 12.0f, .classes = "tool-button"});
		const ElementHandle show = mKit.Button(mFileTools, "Show File", [this] { ShowInExplorer(TextPath(find::ClipByID(mDocument.Get(), mClip).clip->GetAudio()->path)); }, "button half-button");
		GetContext().SetTooltip(show, std::format("In the {}", GetExplorerName()));
		mLocate = mKit.Button(mFileTools, "Replace", [this] { Locate(); }, "button half-button");
		GetContext().SetTooltip(mLocate, "Replace the file in all clips using it");

		mRollBox = mKit.Box(mRoot, "column fill");
		mRoll = std::make_unique<PianoRoll>(studio, mRollBox);
		mSoundBox = mKit.Box(mRoot, "row-top fill");
		mSound = std::make_unique<SoundPanel>(studio, mSoundBox);
	}

	void ClipPanel::Rename() {
		const ClipPlace place = find::ClipByID(mDocument.Get(), mClip);
		if (!place)
			return;
		const ui::Rect box = mKit.GetBox(mName);
		mStudio.GetEntry().Open(mName, {-3.0f, 0.0f, std::max(box.w, 80.0f) + 3.0f, box.h}, place.clip->name, mLife.Guard([this](std::string_view typed) {
			mDocument.Apply("Rename Clip", [&](Draft& draft) { edits::SetClipNames(draft, {mClip}, std::string(typed)); });
		}));
	}

	void ClipPanel::Locate() {
		const ClipPlace place = find::ClipByID(mDocument.Get(), mClip);
		if (!place || !place.clip->GetAudio() || mDialog.IsOpen())
			return;
		const std::string path = place.clip->GetAudio()->path;
		FileDialog::Settings settings;
		settings.title = "Replace File";
		settings.filters = {{"Sounds", GetAudioPattern()}, {"All files", "*.*"}};
		settings.folder = TextPath(path).parent_path();
		mDialog.Open(mStudio.GetNativeWindow(), std::move(settings), [this, path](const std::filesystem::path& picked) { mSession.RelinkFiles({{path, picked}}); });
	}

	std::string ClipPanel::Describe(const Clip& clip) {
		std::string text = std::format("{:g} beats", std::round(clips::GetLength(clip, mStudio.GetTempo()) * 100.0) / 100.0);
		if (const MIDIClip* midi = clip.GetMIDI()) {
			const Sequence* sequence = find::SequenceByID(mDocument.Get(), midi->sequence);
			return std::format("{}, {} notes", text, sequence ? sequence->notes.size() : 0);
		}
		const AudioClip& audio = *clip.GetAudio();
		const SampleStore::Entry& entry = mSession.GetSamples().Request(audio.path);
		text += "\n" + PathText(TextPath(audio.path).filename());
		if (entry.sample)
			text += std::format("\n{:g} kHz, {}, {:.2f} s", entry.sample->rate / 1000.0, entry.sample->IsStereo() ? "stereo" : "mono", entry.sample->GetSeconds());
		else if (entry.state == SampleStore::State::Missing)
			text += "\nFile not found";
		return text;
	}

	void ClipPanel::ShowTools() {
		mGrid->Update();
		mKit.SetClass(mDraw, "button-on", mRoll->IsOn(Command::DrawNotes));
		mKit.SetClass(mHear, "button-on", mPreferences.hearNotes);
		mKit.SetClass(mVelocities, "button-on", mPreferences.showVelocities);
		mKit.SetClass(mMap, "button-on", mPreferences.showNoteMap);
	}

	void ClipPanel::ShowClips() {
		const std::vector<PianoRoll::Layer>& layers = mRoll->GetLayers();
		const auto isSame = [](const PianoRoll::Layer& a, const PianoRoll::Layer& b) { return a.clip == b.clip && a.name == b.name && a.focused == b.focused && a.paint == b.paint; };
		if (std::ranges::equal(layers, mShown, isSame))
			return;
		mShown = layers;
		mKit.Clear(mChips);
		if (layers.size() < 2)
			return;
		for (const PianoRoll::Layer& layer : layers) {
			const ElementHandle chip = mKit.Button(mChips, layer.name, [this, clip = layer.clip] { mStudio.Later(mLife, [this, clip] { mRoll->FocusClip(clip); }); }, "clip-chip");
			mKit.Restyle(chip, [&](ui::Style& style) {
				style.background = ui::Brush::SolidColor(layer.focused ? layer.paint : Mix(theme::kPanel, layer.paint, 0.35f));
				style.color = layer.focused ? ReadableOn(layer.paint) : theme::kText;
			});
		}
	}

	void ClipPanel::Update() {
		mStudio.Report(mDialog.Update());
		const ClipPlace place = find::ClipByID(mDocument.Get(), mWorkspace.clips.GetFocus());
		mKit.SetShown(mNothing, !place);
		mKit.SetShown(mSide, (bool)place);
		const bool notes = place && place.clip->GetMIDI();
		mKit.SetShown(mTools, notes);
		mKit.SetShown(mRollBox, notes);
		mKit.SetShown(mFileTools, place && !notes);
		mKit.SetShown(mSoundBox, place && !notes);
		if (!place) {
			mRoll->Rest();
			return;
		}
		mKit.Settle();
		const Clip& clip = *place.clip;
		mClip = clip.id;
		mOn.SetOn(clip.enabled);
		mKit.SetText(mName, clip.name);
		mKit.SetText(mInfo, Describe(clip));
		if (!notes) {
			mRoll->Rest();
			mPlay.SetOn(mSession.GetPreview().GetFile() == TextPath(clip.GetAudio()->path));
			mSound->Update(clip);
			return;
		}
		const u32 users = find::CountSequenceUsers(mDocument.Get(), clip.GetMIDI()->sequence);
		mKit.SetShown(mLinked, users > 1);
		mKit.SetText(mLinkedText, std::format("Linked ({} clips)", users));
		mRoll->Update();
		ShowTools();
		ShowClips();
	}
}
