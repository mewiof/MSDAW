#include "Views/TrackList.h"

#include "Screen/ExportRange.h"

#include <algorithm>
#include <format>

namespace daw {
	TrackList::TrackList(Studio& studio, ElementHandle parent, LaneSpace& space) : View(studio), mSpace(space), mDrops(studio), mPicker(studio), mPalette(studio) {
		mRoot = mKit.Box(parent, "track-list");
		mHead = mKit.Box(mRoot, "track-head");
		mKit.Label(mHead, "Tracks", "caption fill");
		IconButton(mKit, mHead, Icon::Plus, "Add track (Ctrl+T)", [this] { mStudio.Run(Command::AddTrack); });
		mView = mKit.Box(mRoot, "track-view");
		mGround = std::make_unique<Ground>(*this, mView);
		mFoot = mKit.Box(mRoot, "track-view");
		mStudio.SetTarget(Area::Tracks, this);
	}

	TrackList::~TrackList() {
		mStudio.SetTarget(Area::Tracks, nullptr);
	}

	void TrackList::Update() {
		const Project& project = mDocument.Get();
		const f32 width = mPreferences.trackListWidth;
		const f32 top = (f32)mSpace.GetTop();
		const f32 height = (f32)(mSpace.GetBottom() - mSpace.GetTop());
		mKit.SetWidth(mRoot, width);
		mKit.Place(mHead, 0.0f, 0.0f, width, top);
		mKit.Place(mView, 0.0f, top, width, height);
		mKit.Place(mFoot, 0.0f, (f32)mSpace.GetBottom(), width, (f32)mSpace.GetMaster().GetBottom());

		std::erase_if(mRows, [&](const auto& entry) {
			const Lane* lane = mSpace.GetLanes().Find(entry.first);
			return !lane || mSpace.GetY(*lane) > mSpace.GetBottom() || mSpace.GetY(*lane) + lane->height + lane->automation < top;
		});
		for (const Lane& lane : mSpace.GetLanes().Get()) {
			const f64 y = mSpace.GetY(lane);
			if (y > mSpace.GetBottom() || y + lane.height + lane.automation < top)
				continue;
			std::unique_ptr<TrackRow>& row = mRows[lane.track];
			if (!row)
				row = std::make_unique<TrackRow>(*this, mStudio, mView, lane.track);
			row->Update(*find::TrackByID(project, lane.track), lane, (f32)y - top, width);
		}
		if (mMasterID != project.master->id) {
			mMasterID = project.master->id;
			mMaster = std::make_unique<TrackRow>(*this, mStudio, mFoot, mMasterID);
		}
		mMaster->Update(*project.master, mSpace.GetMaster(), 0.0f, width);
	}

	void TrackList::PressTrack(TrackID track, KeyMod mods) {
		Selection<TrackID>& tracks = mWorkspace.tracks;
		const TrackID master = mDocument.Get().master->id;
		if (HasFlag(mods, KeyMod::Shift) && tracks.GetFocus() && track != master && tracks.GetFocus() != master) {
			const std::vector<Lane>& lanes = mSpace.GetLanes().Get();
			auto from = std::ranges::find(lanes, tracks.GetFocus(), &Lane::track);
			auto to = std::ranges::find(lanes, track, &Lane::track);
			if (from == lanes.end() || to == lanes.end())
				return;
			const TrackID focus = tracks.GetFocus();
			if (to < from)
				std::swap(from, to);
			std::vector<TrackID> range;
			for (auto lane = from; lane <= to; ++lane)
				range.push_back(lane->track);
			tracks.Set(std::move(range), focus);
		} else if (HasFlag(mods, KeyMod::Ctrl) && track != master && !tracks.Contains(master)) {
			tracks.Toggle(track);
			if (tracks.IsEmpty())
				tracks.Select(track);
			mWorkspace.devices.Clear();
		} else {
			mWorkspace.SelectTrack(track);
		}
	}

	void TrackList::Ground::Draw(Painter& painter) {
		painter.Fill(painter.GetArea(), theme::kGround);
		DrawPress(painter, painter.GetArea(), theme::kGhostHover);
		if (IsDropTarget()) {
			const f32 y = (f32)(mList.mSpace.GetLanes().GetHeight() - mList.mDocument.view.scrollY);
			painter.Fill({0.0f, std::clamp(y, 0.0f, painter.GetHeight() - 2.0f), painter.GetWidth(), 2.0f}, theme::kAccent);
		}
	}

	void TrackList::Ground::OnRightClick(Vec2) {
		mList.mStudio.OpenMenu(mList.mLife, {mList.mStudio.MakeItem(Command::AddTrack)});
	}

	void TrackList::Ground::OnDoubleClick(Vec2) {
		mList.mStudio.Run(Command::AddTrack);
	}

	bool TrackList::Ground::OnWheel(Vec2 notches, Vec2) {
		mList.mSpace.Scroll(mList.mDocument.view, -notches.y * 80.0f);
		return true;
	}

	bool TrackList::Ground::OnDragOver(Vec2) {
		return !mList.mStudio.GetDragItem().tracks.empty() || !mList.mDrops.Describe({}).empty();
	}

	void TrackList::Ground::OnDrop(Vec2) {
		const std::vector<TrackID> tracks = mList.mStudio.GetDragItem().tracks;
		const std::vector<Ref<Track>>& all = mList.mDocument.Get().tracks;
		if (tracks.empty())
			mList.mDrops.Drop({}, std::nullopt);
		else if (!all.empty())
			mList.mDocument.Apply("Move Tracks", [&](Draft& draft) { edits::MoveTracks(draft, tracks, all.back()->id, edits::DropSide::After); });
	}

	void TrackList::OpenMenu(TrackID id) {
		const Track* track = find::TrackByID(mDocument.Get(), id);
		if (!track)
			return;
		std::vector<ui::Widgets::MenuItem> items;
		const auto add = [&](std::string label, bool separated, std::function<void()> select) {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.separatorBefore = separated;
			item.onSelect = std::move(select);
			items.push_back(std::move(item));
		};
		items.push_back(mStudio.MakeItem(Command::AddTrack));
		if (track->IsMaster()) {
			mStudio.OpenMenu(mLife, std::move(items));
			return;
		}
		items.push_back(mStudio.MakeItem(Command::RenderTrack));
		items.push_back(mStudio.MakeItem(Command::Rename, true));
		const Vec2 at = GetContext().GetPointerPosition();
		add("Color...", false, [this, at, id, color = track->color] {
			mPalette.Open(at, color, false, [this, id](Color picked, const void* owner) {
				const std::vector<TrackID> targets = mWorkspace.tracks.Contains(id) ? mWorkspace.tracks.Get() : std::vector<TrackID>{id};
				Change(owner, "Track Color", [&](Draft& draft) { edits::SetTrackColor(draft, targets, picked); });
			});
		});
		const bool folded = mDocument.view.tracks[id].folded;
		add(track->IsGroup() ? (folded ? "Unfold" : "Fold") : (folded ? "Restore Height" : "Minimize"), false, [this, id, folded] {
			for (const TrackID other : mWorkspace.tracks.Get())
				mDocument.view.tracks[other].folded = !folded;
			mDocument.view.tracks[id].folded = !folded;
		});
		items.push_back(mStudio.MakeItem(Command::Duplicate, true));
		items.push_back(mStudio.MakeItem(Command::Delete));
		items.push_back(mStudio.MakeItem(Command::Group, true));
		if (track->IsGroup())
			items.push_back(mStudio.MakeItem(Command::Ungroup));
		mStudio.OpenMenu(mLife, std::move(items));
	}

	bool TrackList::CanRun(Command command) const {
		const Project& project = mDocument.Get();
		const Track* focus = find::TrackByID(project, mWorkspace.GetTrack(project));
		const bool tracks = focus && !focus->IsMaster();
		switch (command) {
		case Command::Duplicate:
		case Command::Delete:
		case Command::Rename:
		case Command::ToggleActive:
		case Command::Group:
			return tracks;
		case Command::Ungroup:
			return tracks && focus->IsGroup();
		case Command::RenderTrack:
			return tracks && !mSession.IsExporting();
		case Command::SelectAll:
			return !project.tracks.empty();
		default:
			return false;
		}
	}

	void TrackList::Run(Command command) {
		const std::vector<TrackID> ids = mWorkspace.tracks.Get();
		const TrackID focus = mWorkspace.GetTrack(mDocument.Get());
		switch (command) {
		case Command::Duplicate: {
			mSession.Capture();
			const std::vector<TrackID> copies = mDocument.Apply("Duplicate Tracks", [&](Draft& draft) { return edits::DuplicateTracks(draft, ids); });
			mWorkspace.tracks.Set(copies);
			if (!copies.empty())
				mWorkspace.reveal = copies.front();
			break;
		}
		case Command::Delete:
			mDocument.Apply(ids.size() > 1 ? "Delete Tracks" : "Delete Track", [&](Draft& draft) { edits::RemoveTracks(draft, ids); });
			break;
		case Command::Rename: {
			const auto row = mRows.find(focus);
			if (row != mRows.end())
				row->second->Rename();
			break;
		}
		case Command::ToggleActive: {
			const bool mute = !find::TrackByID(mDocument.Get(), focus)->mixer.mute;
			mDocument.Apply(mute ? "Mute" : "Unmute", [&](Draft& draft) { edits::SetMute(draft, ids, mute); });
			break;
		}
		case Command::Group: {
			const TrackID group = mDocument.Apply("Group Tracks", [&](Draft& draft) { return edits::GroupTracks(draft, ids); });
			mWorkspace.SelectTrack(group);
			break;
		}
		case Command::Ungroup:
			mDocument.Apply("Ungroup Tracks", [&](Draft& draft) { edits::UngroupTrack(draft, focus); });
			break;
		case Command::RenderTrack: {
			const BeatSpan span = screen::GetExportSpan(mDocument.Get(), mDocument.view, screen::GuessExportRange(mDocument.view));
			mStudio.SayThen("Rendering", [this, focus, span] { mStudio.Report(mSession.StartRender(focus, span.start, span.end)); });
			break;
		}
		case Command::SelectAll: {
			std::vector<TrackID> all;
			for (const Lane& lane : mSpace.GetLanes().Get())
				all.push_back(lane.track);
			mWorkspace.tracks.Set(std::move(all), focus);
			break;
		}
		default:
			break;
		}
	}
}
