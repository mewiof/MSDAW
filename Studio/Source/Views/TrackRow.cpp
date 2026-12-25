#include "Views/TrackRow.h"

#include "Views/TrackList.h"

#include <algorithm>
#include <cmath>

namespace daw {
	namespace {
		constexpr f32 kIndent = 15.0f;
		constexpr f32 kStrip = 4.0f;
		constexpr f32 kContent = 22.0f;
		constexpr f32 kMeter = 7.0f;
		constexpr f32 kButton = 24.0f;
		constexpr f32 kLine = 18.0f;
		constexpr f32 kThreeLines = 70.0f;
		constexpr f32 kTwoLines = 46.0f;
		constexpr f32 kLowest = 22.0f;
		constexpr f32 kHighest = 400.0f;
		constexpr f32 kThreshold = 5.0f;
	}

	TrackRow::TrackRow(TrackList& list, Studio& studio, ElementHandle parent, TrackID track) : Canvas(studio.GetKit(), parent, "track-row"), View(studio), mList(list), mTrack(track) {
		TakeDrops();
		mMaster = track == mDocument.Get().master->id;
		mName = mKit.Label(GetElement(), "", "label name");
		const auto button = [&](Icon icon, std::string_view tooltip, Paint lit, std::function<void()> onClick) {
			IconButton::Look look;
			look.size = 13.0f;
			look.lit = lit;
			return IconButton(mKit, GetElement(), icon, tooltip, std::move(onClick), look);
		};
		if (!mMaster) {
			mMute = button(Icon::Speaker, "Mute", theme::kAccent, [this] {
				const Track* track = find::TrackByID(mDocument.Get(), mTrack);
				if (track)
					mDocument.Apply(track->mixer.mute ? "Unmute" : "Mute", [&, on = !track->mixer.mute](Draft& draft) { edits::SetMute(draft, GetTargets(), on); });
			});
			mSolo = button(Icon::Headphones, "Solo (Ctrl to add to other solos)", theme::kSolo, [this] {
				const Track* track = find::TrackByID(mDocument.Get(), mTrack);
				const bool adds = HasFlag(GetMods(), KeyMod::Ctrl);
				if (track)
					mDocument.Apply(track->mixer.solo ? "End Solo" : "Solo", [&, on = !track->mixer.solo](Draft& draft) { edits::SetSolo(draft, GetTargets(), on, !adds); });
			});
			mClose = button(Icon::Close, "Delete track", theme::kDanger, [this] {
				mStudio.Later(mLife, [this] {
					mDocument.Apply("Delete Track", [&](Draft& draft) { edits::RemoveTracks(draft, {mTrack}); });
				});
			});
		}
		mAutomation = button(Icon::Automation, "Automation", theme::kAutomation, [this] {
			TrackView& view = mDocument.view.tracks[mTrack];
			view.automation = !view.automation;
			if (view.automation)
				mWorkspace.reveal = mTrack;
		});
		const auto box = [&](MixerParam param, std::string_view caption) {
			std::unique_ptr<ValueBox> made = std::make_unique<ValueBox>(studio, GetElement(), std::make_unique<ParamSource>(studio, ParamRef{mTrack, (ParamKey)param, GetMixerSpec(param).id}));
			made->SetCaption(std::string(caption));
			return made;
		};
		mVolume = box(MixerParam::Volume, "Vol");
		mPan = box(MixerParam::Pan, "Pan");
		mChooser = mKit.Button(GetElement(), "", [this] { ShowChooser(); }, "button chooser");
		GetContext().SetTooltip(mChooser, "Parameter of the automation lane");
	}

	std::vector<TrackID> TrackRow::GetTargets() const {
		return mWorkspace.tracks.Contains(mTrack) ? mWorkspace.tracks.Get() : std::vector<TrackID>{mTrack};
	}

	void TrackRow::Update(const Track& track, const Lane& lane, f32 y, f32 width) {
		mLane = lane;
		mHeight = (f32)lane.height;
		mIndent = kIndent * (f32)std::min(lane.depth, 6u);
		const auto look = mDocument.view.tracks.find(mTrack);
		mFolded = look != mDocument.view.tracks.end() && look->second.folded;
		mKit.Place(GetElement(), 0.0f, y, width, (f32)(lane.height + lane.automation));

		mKit.SetText(mName, track.name);
		mAutomation.SetOn(lane.automation > 0.0);
		if (!mMaster) {
			mMute.SetOn(track.mixer.mute);
			mMute.SetIcon(track.mixer.mute ? Icon::SpeakerOff : Icon::Speaker);
			mSolo.SetOn(track.mixer.solo);
		}

		const u32 lines = mHeight >= kThreeLines ? 3 : mHeight >= kTwoLines ? 2 : 1;
		const f32 left = mIndent + kContent;
		const f32 right = width - kMeter - 9.0f;
		const f32 top = lines == 1 ? std::round((mHeight - kLine) / 2.0f) - 0.5f : lines == 2 ? std::round((mHeight - kLine * 2.0f - 4.0f) / 2.0f) : 5.0f;
		const bool over = GetContext().GetHovered() == GetElement() || (!mMaster && GetContext().GetHovered() == mClose.GetElement());

		f32 buttonX = left - 5.0f;
		f32 buttonY = top + kLine + 2.0f;
		const u32 buttons = mMaster ? 1 : lines == 1 ? 2 : 3;
		f32 nameRight = right;
		if (lines < 3) {
			buttonX = right - kButton * (f32)buttons + 4.0f;
			buttonY = top - 1.0f;
			nameRight = buttonX - 2.0f;
		} else if (over && !mMaster) {
			nameRight -= kLine;
		}
		const auto place = [&](const IconButton& button, bool shown) {
			mKit.SetShown(button.GetElement(), shown);
			if (!shown)
				return;
			mKit.Place(button.GetElement(), buttonX, buttonY, kButton - 2.0f, kLine + 2.0f);
			buttonX += kButton;
		};
		if (!mMaster) {
			place(mMute, true);
			place(mSolo, true);
			mKit.SetShown(mClose.GetElement(), over && lines == 3);
			mKit.Place(mClose.GetElement(), right - kLine, top, kLine, kLine);
		}
		place(mAutomation, lines > 1 || mMaster);
		const f32 nameLeft = left + (lane.group ? 17.0f : 0.0f);
		mNameWidth = std::max(nameRight - nameLeft, 0.0f);
		mKit.Place(mName, nameLeft, top, mNameWidth, kLine);
		GetContext().SetTint(mName, Paint::White());

		const f32 boxY = lines == 3 ? top + kLine * 2.0f + 8.0f : top + kLine + 4.0f;
		const f32 boxWidth = (right - left - 6.0f) / 2.0f;
		for (ValueBox* box : {mVolume.get(), mPan.get()})
			mKit.SetShown(box->GetElement(), lines > 1);
		mKit.Place(mVolume->GetElement(), left, boxY, boxWidth, kLine);
		mKit.Place(mPan->GetElement(), left + boxWidth + 6.0f, boxY, boxWidth, kLine);

		const bool open = lane.automation > 0.0;
		mKit.SetShown(mChooser, open);
		if (open) {
			const ParamRef shown = screen::GetShownParam(mDocument.Get(), mDocument.view, mTrack);
			if (!mShownValue || !(shown == mShown)) {
				mShown = shown;
				if (mShownValue)
					mShownValue->SetSource(std::make_unique<ParamSource>(mStudio, shown));
				else
					mShownValue = std::make_unique<ValueBox>(mStudio, GetElement(), std::make_unique<ParamSource>(mStudio, shown));
			}
			mKit.SetText(mChooser, shown.owner == OwnerID(mTrack) ? mSession.GetControls().GetName(shown) : mSession.GetControls().Describe(shown));
			mKit.Place(mChooser, left, mHeight + 9.0f, right - left, theme::kControlHeight);
			mKit.Place(mShownValue->GetElement(), left, mHeight + 34.0f, right - left, kLine);
		}
		if (mShownValue)
			mKit.SetShown(mShownValue->GetElement(), open);

		mMeter.Update(mEngine.TakePeak(mTrack), mStudio.GetSeconds());
		SetCursor(mHand == Hand::Height || (GetContext().GetHovered() == GetElement() && IsOnEdge(GetMouse())) ? SystemCursor::ResizeNS : SystemCursor::Arrow);
	}

	void TrackRow::ShowChooser() {
		mWorkspace.SelectTrack(mTrack);
		ParamPicker::Options options;
		options.marked = [this](const ParamRef& param) { return param == mShown; };
		mList.GetPicker().Open(mChooser, mList.GetPicker().MakeSections(mTrack), mLife.Guard([this](const ParamRef& param) { mDocument.view.tracks[mTrack].shown = param; }), std::move(options));
	}

	void TrackRow::Rename() {
		if (mMaster)
			return;
		const ui::Rect row = mKit.GetBox(GetElement());
		const ui::Rect name = mKit.GetBox(mName);
		mStudio.GetEntry().Open(GetElement(), {name.x - row.x - 4.0f, name.y - row.y - 1.0f, std::max(name.w, 80.0f) + 8.0f, name.h + 2.0f}, find::TrackByID(mDocument.Get(), mTrack)->name, mLife.Guard([this](std::string_view typed) {
			mDocument.Apply("Rename Track", [&](Draft& draft) { edits::SetTrackName(draft, mTrack, std::string(typed)); });
		}));
	}

	void TrackRow::Draw(Painter& painter) {
		const Track* track = find::TrackByID(mDocument.Get(), mTrack);
		if (!track)
			return;
		const f32 width = painter.GetWidth();
		const bool selected = mWorkspace.tracks.Contains(mTrack);
		const bool focused = mWorkspace.GetTrack(mDocument.Get()) == mTrack;
		painter.Fill({0.0f, 0.0f, width, mHeight}, selected ? (focused ? theme::kDeviceTitle : theme::kLaneSelected) : mLane.group || mMaster ? theme::kHeader : theme::kPanel);
		if (mHand == Hand::Row)
			DrawPress(painter, {0.0f, 0.0f, width, mHeight});
		if (mLane.automation > 0.0)
			painter.Fill({0.0f, mHeight, width, (f32)mLane.automation}, theme::kWell);

		std::vector<const Track*> around;
		for (const Track* parent = find::ParentOf(mDocument.Get(), mTrack); parent; parent = find::ParentOf(mDocument.Get(), parent->id))
			around.insert(around.begin(), parent);
		for (usize i = 0; i < around.size(); ++i)
			painter.Fill({kIndent * (f32)i, 0.0f, kStrip, painter.GetHeight()}, ToPaint(around[i]->color));
		painter.Fill({mIndent, 0.0f, kStrip, painter.GetHeight()}, mMaster ? theme::kPressed : ToPaint(track->color));

		if (!mMaster) {
			const f32 middle = mHeight >= kThreeLines ? 14.0f : mHeight >= kTwoLines ? std::round((mHeight - kLine * 2.0f - 4.0f) / 2.0f) + 9.0f : mHeight / 2.0f - 0.5f;
			const Vec2 mouse = GetMouse();
			const bool over = IsHovered() && mouse.x >= mIndent + kStrip && mouse.x < mIndent + kContent && mouse.y < middle + 10.0f;
			painter.Icon(mFolded ? Icon::CaretRight : Icon::CaretDown, mIndent + 13.0f, middle, 10.0f, over ? theme::kText : theme::kTextMuted);
			if (mLane.group)
				painter.Icon(Icon::Folder, mIndent + kContent + 7.0f, middle, 13.0f, theme::kTextMuted);
		}
		mMeter.Draw(painter, {width - kMeter - 4.0f, 3.0f, kMeter, mHeight - 7.0f});
		painter.Horizontal(painter.GetHeight() - 1.0f, 0.0f, width, theme::kDivider);

		if (IsDropTarget()) {
			if (mStudio.GetDragItem().tracks.empty()) {
				painter.Frame({0.0f, 0.0f, width, mHeight}, theme::kAccent, 2.0f);
			} else if (const std::optional<edits::DropSide> side = GetSide(GetMouse())) {
				if (*side == edits::DropSide::Inside)
					painter.Frame({mIndent, 0.0f, width - mIndent, mHeight}, theme::kAccent, 2.0f);
				else
					painter.Fill({mIndent, *side == edits::DropSide::Before ? 0.0f : painter.GetHeight() - 2.0f, width - mIndent, 2.0f}, theme::kAccent);
			}
		}
	}

	void TrackRow::OnPress(Vec2 at) {
		mFrom = at;
		mCollapse = false;
		mWorkspace.area = Area::Tracks;
		if (IsOnEdge(at)) {
			mHand = Hand::Height;
			mFromHeight = mHeight;
			return;
		}
		if (!mMaster && at.x >= mIndent + kStrip && at.x < mIndent + kContent && at.y < std::min(mHeight, 26.0f)) {
			mDocument.view.tracks[mTrack].folded = !mFolded;
			mHand = Hand::None;
			return;
		}
		mHand = Hand::Row;
		mCollapse = !HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Shift) && mWorkspace.tracks.Contains(mTrack) && mWorkspace.tracks.GetCount() > 1;
		if (mCollapse)
			mWorkspace.tracks.Focus(mTrack);
		else
			mList.PressTrack(mTrack, GetMods());
	}

	void TrackRow::OnDrag(Vec2 at) {
		if (mHand == Hand::Height) {
			const f32 height = std::clamp(mFromHeight + at.y - mFrom.y, kLowest, kHighest);
			for (const TrackID track : GetTargets()) {
				TrackView& view = mDocument.view.tracks[track];
				view.height = height;
				if (const Lane* lane = mList.GetSpace().Find(track); lane && !lane->group)
					view.folded = false;
			}
		} else if (mHand == Hand::Row && !mMaster && std::hypot(at.x - mFrom.x, at.y - mFrom.y) > kThreshold) {
			mHand = Hand::None;
			DragItem item;
			item.tracks = GetTargets();
			const std::string text = item.tracks.size() > 1 ? std::to_string(item.tracks.size()) + " tracks" : find::TrackByID(mDocument.Get(), mTrack)->name;
			mStudio.StartDrag(std::move(item), text);
		}
	}

	void TrackRow::OnRelease() {
		if (mHand == Hand::Row && mCollapse)
			mWorkspace.SelectTrack(mTrack);
		mHand = Hand::None;
	}

	void TrackRow::OnDoubleClick(Vec2 at) {
		if (IsOnEdge(at)) {
			for (const TrackID track : GetTargets())
				mDocument.view.tracks[track].height = 0.0f;
		} else if (at.x >= mIndent + kContent && at.y < std::min(mHeight, 26.0f)) {
			Rename();
		}
	}

	void TrackRow::OnRightClick(Vec2) {
		mWorkspace.area = Area::Tracks;
		if (!mWorkspace.tracks.Contains(mTrack))
			mWorkspace.SelectTrack(mTrack);
		else
			mWorkspace.tracks.Focus(mTrack);
		mList.OpenMenu(mTrack);
	}

	bool TrackRow::OnWheel(Vec2 notches, Vec2) {
		if (!mMaster)
			mList.GetSpace().Scroll(mDocument.view, -notches.y * 80.0f);
		return true;
	}

	void TrackRow::OnPan(Vec2 distance) {
		if (!mMaster)
			mList.GetSpace().Scroll(mDocument.view, -distance.y);
	}

	std::optional<edits::DropSide> TrackRow::GetSide(Vec2 at) const {
		const std::vector<TrackID>& tracks = mStudio.GetDragItem().tracks;
		if (tracks.empty() || mMaster)
			return std::nullopt;
		for (const TrackID id : tracks) {
			const Track* track = find::TrackByID(mDocument.Get(), id);
			if (!track || find::IsInside(*track, mTrack))
				return std::nullopt;
		}
		const f32 part = at.y / std::max(mHeight, 1.0f);
		if (mLane.group && part > 0.3f && (part < 0.7f || !mFolded))
			return edits::DropSide::Inside;
		return part < 0.5f ? edits::DropSide::Before : edits::DropSide::After;
	}

	bool TrackRow::OnDragOver(Vec2 at) {
		if (!mStudio.GetDragItem().tracks.empty())
			return GetSide(at).has_value();
		return !mList.GetDrops().Describe(mTrack).empty();
	}

	void TrackRow::OnDrop(Vec2 at) {
		const std::vector<TrackID> tracks = mStudio.GetDragItem().tracks;
		if (tracks.empty()) {
			mList.GetDrops().Drop(mTrack, std::nullopt);
			return;
		}
		if (const std::optional<edits::DropSide> side = GetSide(at))
			mDocument.Apply("Move Tracks", [&](Draft& draft) { edits::MoveTracks(draft, tracks, mTrack, *side); });
	}
}
