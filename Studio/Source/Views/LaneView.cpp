#include "Views/LaneView.h"

#include "Base/File.h"
#include "Edit/NoteEdits.h"
#include "Edit/TrackEdits.h"
#include "Format/MIDIFile.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kEdge = 8.0f;
		constexpr f32 kThreshold = 4.0f;
		constexpr f32 kBrace = 9.0f;
		constexpr f32 kBraceHeight = 4.0f;
		constexpr f32 kFadeHandle = 9.0f;
		constexpr f32 kBarEnd = 8.0f;
		constexpr f64 kFreeBeats = 100.0;
		constexpr f64 kNewClip = 4.0;

		bool IsBar(f32 y, f32 height) {
			return y >= height - theme::kScrollBar;
		}
	}

	LaneView::LaneView(Studio& studio, ElementHandle parent, LaneSpace& space) : TimeCanvas(studio, parent, "fill", {}), mSpace(space), mClips(studio), mCurves(studio, GetElement()), mDrops(studio) {
		TakeDrops();
		mStudio.SetTarget(Area::Automation, &mCurves);
	}

	LaneView::~LaneView() {
		mStudio.SetTarget(Area::Automation, nullptr);
		if (mDocument.GetDragOwner() == this)
			mDocument.EndDrag();
	}

	void LaneView::Update() {
		const ProjectView& view = mDocument.view;
		mTime = {view.scrollBeat, view.pixelsPerBeat};
		if (mMeasured != mDocument.GetRef()) {
			mMeasured = mDocument.GetRef();
			mContent = edits::GetContentEnd(*mMeasured);
		}
		const bool lanes = mHand == Part::Clip || mHand == Part::Lane;
		UpdateTime(lanes ? (f32)mSpace.GetTop() : -1e6f, lanes ? (f32)mSpace.GetBottom() : 1e6f);
		ScrollTo(mTime.beat);
		mClips.Begin();
		SetCursor(mHand != Part::None ? GetCursor(mHand) : IsHovered() ? GetCursor(Find(GetMouse()).part) : SystemCursor::Arrow);
	}

	void LaneView::SetTime(const TimeView& time) {
		mTime = time;
		mDocument.view.scrollBeat = time.beat;
		mDocument.view.pixelsPerBeat = time.pixelsPerBeat;
	}

	f64 LaneView::GetEnd() const {
		const ProjectView& view = mDocument.view;
		return std::max({kFreeBeats, mContent, view.selectionEnd, view.loopEnd, mEngine.GetBeat()}) + GetShown() * 0.5;
	}

	bool LaneView::IsCarrying() const {
		return mHand == Part::Curve ? mCurves.IsHeld() : mMoved && mHand != Part::Bar && mHand != Part::BarStart && mHand != Part::BarEnd && mHand != Part::SideBar;
	}

	ScrollBar LaneView::MakeBar() const {
		return {2.0, GetWidth() - 4.0, std::max(GetEnd(), mTime.beat + GetShown()), GetShown(), mTime.beat};
	}

	ScrollBar LaneView::MakeSideBar() const {
		const f64 room = mSpace.GetBottom() - mSpace.GetTop();
		return {mSpace.GetTop() + 2.0, room - 4.0, room + mSpace.GetRange(), room, mDocument.view.scrollY};
	}

	void LaneView::RevealClip() {
		const ClipPlace place = find::ClipByID(mDocument.Get(), mWorkspace.clips.GetFocus());
		if (!place)
			return;
		ScrollTo(mTime.Reveal(place.clip->start, clips::GetEnd(*place.clip, mStudio.GetTempo()), GetTimeWidth()));
		mSpace.Reveal(mDocument.view, place.track->id);
	}

	LaneView::Hit LaneView::Find(Vec2 at) const {
		const ProjectView& view = mDocument.view;
		if (at.y < mSpace.GetTop()) {
			if (at.y < kBrace && view.loopEnd > view.loopStart) {
				const f32 start = ToX(view.loopStart);
				const f32 end = ToX(view.loopEnd);
				const f32 reach = std::min(kEdge * 0.75f, (end - start) / 3.0f);
				if (std::abs(at.x - start) < reach)
					return {Part::LoopStart};
				if (std::abs(at.x - end) < reach)
					return {Part::LoopEnd};
				if (at.x > start && at.x < end)
					return {Part::Loop};
			}
			return {Part::Ruler};
		}
		if (IsBar(at.y, GetHeight())) {
			const ScrollBar bar = MakeBar();
			const f64 from = at.x - bar.GetThumb();
			const f64 length = bar.GetThumbLength();
			if (from >= 0.0 && from < length && length > kBarEnd * 3.0f)
				return {from < kBarEnd ? Part::BarStart : from > length - kBarEnd ? Part::BarEnd : Part::Bar};
			return {Part::Bar};
		}
		if (at.x >= GetWidth() - theme::kScrollBar && at.y < mSpace.GetBottom() && MakeSideBar().IsNeeded())
			return {Part::SideBar};
		const Lane* lane = mSpace.At(at.y);
		if (!lane)
			return {Part::Lane};
		const f32 y = at.y - (f32)mSpace.GetY(*lane);
		if (y >= lane->height)
			return {Part::Curve, lane};

		const Track* track = find::TrackByID(mDocument.Get(), lane->track);
		if (!track)
			return {Part::Lane, lane};
		for (const Ref<Clip>& clip : track->clips) {
			const f32 left = ToX(clip->start);
			const f32 right = ToX(clips::GetEnd(*clip, mStudio.GetTempo()));
			const f32 spare = std::max((5.0f - (right - left)) * 0.5f, 0.0f);
			if (at.x < left - spare || at.x > right + spare)
				continue;
			const f32 height = GetClipHeight(*lane);
			if (const AudioClip* audio = clip->GetAudio(); audio && ClipPainter::HasStrip(height) && right - left > 36.0f && y >= ClipPainter::kStrip && y < ClipPainter::kStrip + kFadeHandle) {
				const f32 in = left + (f32)(audio->fadeIn * mTime.pixelsPerBeat);
				const f32 out = right - (f32)(audio->fadeOut * mTime.pixelsPerBeat);
				if (at.x >= in - 1.0f && at.x < in + kFadeHandle)
					return {Part::FadeIn, lane, clip->id};
				if (at.x >= out - kFadeHandle && at.x < out + 1.0f)
					return {Part::FadeOut, lane, clip->id};
			}
			const f32 edge = std::min(kEdge, (right - left) * 0.25f);
			return {at.x < left + edge ? Part::ClipStart : at.x > right - edge ? Part::ClipEnd : Part::Clip, lane, clip->id};
		}
		return {Part::Lane, lane};
	}

	SystemCursor LaneView::GetCursor(Part part) const {
		switch (part) {
		case Part::LoopStart:
		case Part::LoopEnd:
		case Part::BarStart:
		case Part::BarEnd:
		case Part::ClipStart:
		case Part::ClipEnd:
		case Part::FadeIn:
		case Part::FadeOut:
			return SystemCursor::ResizeEW;
		case Part::Loop:
		case Part::Clip:
			return SystemCursor::Hand;
		default:
			return SystemCursor::Arrow;
		}
	}

	std::optional<CurveLane::Strip> LaneView::FindStrip(const Lane& lane) {
		if (lane.automation <= 0.0)
			return std::nullopt;
		const ui::Rect area(0.0f, (f32)(mSpace.GetY(lane) + lane.height), GetWidth(), (f32)lane.automation - 1.0f);
		CurveLane::Strip strip;
		if (!mCurves.Describe(screen::GetShownParam(mDocument.Get(), mDocument.view, lane.track), area, mTime, mStudio.GetStep(), strip))
			return std::nullopt;
		return strip;
	}

	void LaneView::Draw(Painter& painter) {
		const f32 width = painter.GetWidth();
		const f32 top = (f32)mSpace.GetTop();
		const f32 middle = (f32)mSpace.GetBottom();
		const Lane& master = mSpace.GetMaster();
		const f32 bottom = middle + (f32)master.GetBottom();
		const f64 step = mStudio.GetStep();
		painter.Fill(painter.GetArea(), theme::kGround);

		painter.PushClip({0.0f, top, width, middle - top});
		const auto isVisible = [&](const Lane& lane) { return mSpace.GetY(lane) < middle && mSpace.GetY(lane) + lane.height + lane.automation > top; };
		for (const Lane& lane : mSpace.GetLanes().Get()) {
			if (isVisible(lane))
				DrawLane(painter, lane);
		}
		DrawGrid(painter, {0.0f, top, width, middle - top}, step);
		for (const Lane& lane : mSpace.GetLanes().Get()) {
			const Track* track = isVisible(lane) ? find::TrackByID(mDocument.Get(), lane.track) : nullptr;
			if (!track)
				continue;
			const f32 y = (f32)mSpace.GetY(lane);
			if (track->IsGroup())
				DrawGroup(painter, *track, y, GetClipHeight(lane));
			else
				DrawClips(painter, *track, y, GetClipHeight(lane));
			DrawAutomation(painter, lane);
		}
		DrawRecording(painter);
		painter.PopClip();

		painter.PushClip({0.0f, middle, width, bottom - middle});
		DrawLane(painter, master);
		DrawGrid(painter, {0.0f, middle, width, bottom - middle}, step);
		DrawAutomation(painter, master);
		painter.Fill({0.0f, middle, width, 1.0f}, theme::kDivider);
		painter.PopClip();

		const ProjectView& view = mDocument.view;
		const ui::Rect below(0.0f, top, width, bottom - top);
		if (view.selectionEnd > view.selectionStart) {
			const f32 from = ToX(view.selectionStart);
			painter.PushClip(below);
			painter.Fill({from, top, ToX(view.selectionEnd) - from, bottom - top}, theme::kSelectionFill);
			painter.PopClip();
		}
		painter.PushClip({0.0f, top, width, middle - top});
		DrawHand(painter);
		DrawDrop(painter);
		painter.PopClip();

		DrawTop(painter);
		DrawFlag(painter, {0.0f, top - 6.0f, width, bottom - top + 6.0f}, view.selectionStart, WithAlpha(theme::kAccent, 0.8f), 4.0f);
		DrawFlag(painter, {0.0f, top * 0.5f, width, bottom - top * 0.5f}, mEngine.GetBeat(), theme::kPlayhead, 5.0f);

		const Vec2 mouse = GetMouse();
		const f32 barTop = painter.GetHeight() - theme::kScrollBar;
		painter.Fill({0.0f, barTop, width, theme::kScrollBar}, theme::kChrome);
		DrawBar(painter, MakeBar(), false, barTop, theme::kScrollBar, GetThumbPaint(IsHovered() && mHand == Part::None && IsBar(mouse.y, painter.GetHeight()), mHand == Part::Bar || mHand == Part::BarStart || mHand == Part::BarEnd));
		if (const ScrollBar bar = MakeSideBar(); bar.IsNeeded())
			DrawBar(painter, bar, true, width - theme::kScrollBar, theme::kScrollBar, GetThumbPaint(IsHovered() && mHand == Part::None && mouse.x >= width - theme::kScrollBar, mHand == Part::SideBar));

		std::string plate;
		const auto position = [&](f64 beat) { return grid::FormatPosition(beat, mDocument.Get().signature); };
		if (mHand == Part::Clip && mMoved) {
			const auto item = std::ranges::find(mCarried.GetItems(), mGrabbed, &ClipDrag::Item::clip);
			if (item != mCarried.GetItems().end())
				plate = std::format("{}{}", HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Alt) ? "Copy to " : "", position(item->start));
		} else if ((mHand == Part::ClipStart || mHand == Part::ClipEnd) && mMoved) {
			if (const ClipPlace place = find::ClipByID(mDocument.Get(), mGrabbed))
				plate = position(mHand == Part::ClipStart ? place.clip->start : clips::GetEnd(*place.clip, mStudio.GetTempo()));
		} else if ((mHand == Part::Ruler && mMoved) || mHand == Part::LoopStart || mHand == Part::LoopEnd || mHand == Part::Loop) {
			plate = mHand == Part::Ruler ? std::format("{} - {}", position(view.selectionStart), position(view.selectionEnd)) : std::format("{} - {}", position(view.loopStart), position(view.loopEnd));
		} else if (mHand == Part::Curve || (mHand == Part::None && IsHovered())) {
			const Lane* lane = mHand == Part::Curve ? mSpace.Find(mFromTrack) : mSpace.At(mouse.y);
			if (lane && (mHand == Part::Curve || mouse.y >= mSpace.GetY(*lane) + lane->height)) {
				if (const std::optional<CurveLane::Strip> strip = FindStrip(*lane))
					plate = mCurves.GetPlate(*strip, mouse);
			}
		}
		if (!plate.empty())
			DrawPlate(painter, mouse, plate);
	}

	void LaneView::DrawLane(Painter& painter, const Lane& lane) {
		const f32 y = (f32)mSpace.GetY(lane);
		const f32 width = painter.GetWidth();
		const bool selected = mWorkspace.tracks.Contains(lane.track);
		const bool master = lane.track == mSpace.GetMaster().track;
		painter.Fill({0.0f, y, width, (f32)lane.height}, selected ? theme::kLaneSelected : master || lane.group ? theme::kLaneGroup : theme::kLane);
		if (lane.automation > 0.0)
			painter.Fill({0.0f, y + (f32)lane.height, width, (f32)lane.automation}, theme::kWell);
		painter.Horizontal(y + (f32)(lane.height + lane.automation) - 1.0f, 0.0f, width, theme::kDivider);
	}

	void LaneView::DrawClips(Painter& painter, const Track& track, f32 top, f32 height) {
		const f32 width = painter.GetWidth();
		const TempoMap& tempo = mStudio.GetTempo();
		const bool carried = mHand == Part::Clip && mMoved && !HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Alt);
		const ClipID under = mHand == Part::FadeIn || mHand == Part::FadeOut ? mGrabbed : mHand == Part::None && IsHovered() ? Find(GetMouse()).clip : ClipID();
		for (const Ref<Clip>& clip : track.clips) {
			ClipPainter::Look look;
			look.left = mTime.ToX(clip->start);
			if (look.left > width)
				break;
			look.right = mTime.ToX(clips::GetEnd(*clip, tempo));
			if (look.right < 0.0)
				continue;
			look.top = top;
			look.height = height;
			look.pixelsPerBeat = mTime.pixelsPerBeat;
			look.paint = ToPaint(track.color);
			look.selected = mWorkspace.clips.Contains(clip->id);
			look.focused = look.selected && mWorkspace.clips.GetCount() > 1 && mWorkspace.clips.GetFocus() == clip->id;
			look.held = mHand != Part::None && mGrabbed == clip->id;
			look.faded = track.mixer.mute || (carried && look.selected);
			look.handles = clip->id == under && clip->GetAudio() && ClipPainter::HasStrip(height) && look.right - look.left > 36.0;
			mClips.Draw(painter, clip, look);
		}
	}

	void LaneView::DrawGroup(Painter& painter, const Track& group, f32 top, f32 height) {
		std::vector<const Track*> tracks;
		find::ForEachTrack(group.children, [&](const Track& track, u32) {
			if (!track.IsGroup())
				tracks.push_back(&track);
		});
		if (tracks.empty())
			return;
		const TempoMap& tempo = mStudio.GetTempo();
		const f32 band = (height - 4.0f) / (f32)tracks.size();
		for (usize i = 0; i < tracks.size(); ++i) {
			const f32 y = top + 2.0f + band * (f32)i;
			for (const Ref<Clip>& clip : tracks[i]->clips) {
				const f32 from = ToX(clip->start);
				if (from > painter.GetWidth())
					break;
				const f32 to = ToX(clips::GetEnd(*clip, tempo));
				const Paint paint = clip->enabled && !tracks[i]->mixer.mute ? ToPaint(tracks[i]->color) : theme::kClipDisabled;
				painter.Fill({from, y, std::max(to - from - 1.0f, 1.0f), std::max(band - 1.0f, painter.GetPixel())}, WithAlpha(paint, 0.75f));
			}
		}
	}

	void LaneView::DrawAutomation(Painter& painter, const Lane& lane) {
		if (lane.automation <= 0.0)
			return;
		const std::optional<CurveLane::Strip> strip = FindStrip(lane);
		if (!strip) {
			painter.Text({8.0f, (f32)(mSpace.GetY(lane) + lane.height), painter.GetWidth() - 16.0f, (f32)lane.automation}, "Plugin not loaded", {.size = theme::kFontCaption, .paint = theme::kTextDim});
			return;
		}
		const Vec2 mouse = GetMouse();
		const bool over = IsHovered() && strip->area.Contains(mouse) && (mHand == Part::None || mHand == Part::Curve) && !IsBar(mouse.y, GetHeight());
		painter.PushClip(strip->area);
		mCurves.Draw(painter, *strip, over ? &mouse : nullptr);
		painter.PopClip();
	}

	void LaneView::DrawRecording(Painter& painter) {
		const Recorder& recorder = mSession.GetRecorder();
		const Lane* lane = recorder.IsRecording() ? mSpace.Find(recorder.GetTrack()) : nullptr;
		if (!lane)
			return;
		const f32 y = (f32)mSpace.GetY(*lane);
		const f32 height = GetClipHeight(*lane);
		const f32 from = ToX(recorder.GetStart());
		const f32 width = std::max(ToX(recorder.GetEnd()) - from, 1.0f);
		painter.Fill({from, y, width, height}, WithAlpha(theme::kRecording, 0.35f));
		painter.Frame({from, y, width, height}, theme::kRecording);
		const std::vector<Note>& notes = recorder.GetNotes();
		if (notes.empty())
			return;
		const auto [lowest, highest] = std::ranges::minmax(notes, {}, &Note::pitch);
		const f32 rows = (f32)(highest.pitch - lowest.pitch + 1);
		const f32 row = std::min((height - 6.0f) / rows, 6.0f);
		const f32 first = y + (height - row * rows) / 2.0f;
		for (const Note& note : notes) {
			const f32 x = ToX(note.start);
			painter.Fill({x, first + (f32)(highest.pitch - note.pitch) * row, std::max(ToX(note.GetEnd()) - x, 1.0f), std::max(row - 1.0f, 1.0f)}, theme::kText);
		}
	}

	void LaneView::DrawHand(Painter& painter) {
		if (mHand == Part::Clip && mMoved) {
			for (const ClipDrag::Item& item : mCarried.GetItems()) {
				ClipPainter::Look look;
				look.left = mTime.ToX(item.start);
				look.right = look.left + clips::GetLength(*item.original, mStudio.GetTempo()) * mTime.pixelsPerBeat;
				if (look.right < 0.0 || look.left > painter.GetWidth())
					continue;
				const Lane* lane = mSpace.Find(item.track);
				const Track* track = find::TrackByID(mDocument.Get(), item.track);
				if (!lane || !track)
					continue;
				look.top = (f32)mSpace.GetY(*lane);
				look.height = GetClipHeight(*lane);
				look.pixelsPerBeat = mTime.pixelsPerBeat;
				look.paint = ToPaint(track->color);
				look.selected = true;
				mClips.Draw(painter, item.original, look);
			}
		}
		if (mHand == Part::Lane) {
			const Lane* from = mSpace.Find(mFromTrack);
			const Lane* to = mSpace.Find(mToTrack);
			if (from && to) {
				const f32 top = (f32)std::min(mSpace.GetY(*from), mSpace.GetY(*to));
				const f32 bottom = (f32)std::max(mSpace.GetY(*from) + from->height, mSpace.GetY(*to) + to->height);
				const f32 left = ToX(std::min(mFromBeat, mToBeat));
				const f32 right = std::max(ToX(std::max(mFromBeat, mToBeat)), left + 1.0f);
				painter.Fill({left, top, right - left, bottom - top}, theme::kSelectionFill);
				painter.Frame({left, top, right - left, bottom - top}, theme::kSelectionStroke);
			}
		}
	}

	void LaneView::DrawDrop(Painter& painter) {
		if (!IsDropTarget())
			return;
		const Vec2 mouse = GetMouse();
		const Lane* lane = mSpace.At(mouse.y);
		const std::string text = mDrops.Describe(lane ? lane->track : TrackID());
		if (text.empty())
			return;
		const f32 width = painter.GetWidth();
		const f32 y = lane ? (f32)mSpace.GetY(*lane) : (f32)std::min(mSpace.GetTop() + mSpace.GetLanes().GetHeight() - mDocument.view.scrollY, mSpace.GetBottom() - 4.0);
		if (lane && mStudio.GetDragItem().files.empty()) {
			painter.Frame({0.0f, y, width, (f32)lane->height}, theme::kAccent, 2.0f);
		} else if (lane) {
			const f32 x = ToX(grid::Snap(ToBeat(mouse.x), mStudio.GetStep()));
			painter.Fill({0.0f, y, width, (f32)lane->height}, theme::kAccentWash);
			painter.Fill({x - 1.0f, y, 2.0f, (f32)lane->height}, theme::kAccent);
		} else {
			painter.Fill({0.0f, y, width, 2.0f}, theme::kAccent);
		}
		DrawPlate(painter, mouse, text);
	}

	void LaneView::DrawTop(Painter& painter) {
		const ProjectView& view = mDocument.view;
		const f32 width = painter.GetWidth();
		const f32 top = (f32)mSpace.GetTop();
		DrawRuler(painter, {0.0f, 0.0f, width, top});
		painter.PushClip({0.0f, 0.0f, width, top});
		if (view.selectionEnd > view.selectionStart) {
			const f32 from = ToX(view.selectionStart);
			painter.Fill({from, kBraceHeight, ToX(view.selectionEnd) - from, top - kBraceHeight}, theme::kSelectionFill);
		}
		if (view.loopEnd > view.loopStart) {
			const f32 from = ToX(view.loopStart);
			const f32 length = std::max(ToX(view.loopEnd) - from, 2.0f);
			const Part part = mHand != Part::None ? mHand : IsHovered() ? Find(GetMouse()).part : Part::None;
			const bool lit = part == Part::Loop || part == Part::LoopStart || part == Part::LoopEnd;
			if (view.loopEnabled)
				painter.Fill({from, kBraceHeight, length, top - kBraceHeight}, theme::kAccentWash);
			painter.Fill({from, 0.0f, length, kBraceHeight}, view.loopEnabled ? (lit ? theme::kAccentHover : theme::kAccent) : lit ? theme::kPressed : theme::kHover);
			painter.Fill({from, 0.0f, 2.0f, kBraceHeight * 2.0f}, view.loopEnabled ? theme::kAccent : theme::kPressed);
			painter.Fill({from + length - 2.0f, 0.0f, 2.0f, kBraceHeight * 2.0f}, view.loopEnabled ? theme::kAccent : theme::kPressed);
		}
		painter.PopClip();
	}

	void LaneView::OnPress(Vec2 at) {
		const Hit hit = Find(at);
		const KeyMod mods = GetMods();
		const bool adds = HasAnyFlag(mods, KeyMod::Ctrl | KeyMod::Shift);
		mHand = hit.part;
		mMoved = false;
		mAfter = After::Nothing;
		mFrom = at;
		mFromBeat = ToBeat(at.x);
		mFromTrack = hit.lane ? hit.lane->track : TrackID();
		mGrabbed = hit.clip;
		if (hit.part != Part::Curve && hit.part != Part::Bar && hit.part != Part::BarStart && hit.part != Part::BarEnd && hit.part != Part::SideBar)
			mWorkspace.area = Area::Arrangement;

		switch (hit.part) {
		case Part::Ruler:
			mFromBeat = grid::Snap(mFromBeat, GetStep(!HasFlag(mods, KeyMod::Shift)));
			mSession.SetMarker(mFromBeat);
			break;
		case Part::LoopStart:
		case Part::LoopEnd:
		case Part::Loop:
			mLoopStart = mDocument.view.loopStart;
			mLoopEnd = mDocument.view.loopEnd;
			break;
		case Part::Bar:
		case Part::BarStart:
		case Part::BarEnd: {
			const ScrollBar bar = MakeBar();
			mThumb = bar.GetThumb() - at.x;
			if (mThumb > 0.0 || mThumb < -bar.GetThumbLength())
				mThumb = -bar.GetThumbLength() * 0.5;
			mHeldTime = mTime;
			mHeldEnd = bar.total;
			MoveBar(at);
			break;
		}
		case Part::SideBar: {
			const ScrollBar bar = MakeSideBar();
			mThumb = bar.GetThumb() - at.y;
			if (mThumb > 0.0 || mThumb < -bar.GetThumbLength())
				mThumb = -bar.GetThumbLength() * 0.5;
			MoveBar(at);
			break;
		}
		case Part::Clip:
		case Part::ClipStart:
		case Part::ClipEnd:
		case Part::FadeIn:
		case Part::FadeOut:
			PressClip(hit.clip, mods);
			break;
		case Part::Lane:
			mBefore = adds ? mWorkspace.clips.Get() : std::vector<ClipID>();
			if (!adds) {
				mWorkspace.clips.Clear();
				mWorkspace.points.Clear();
			}
			if (hit.lane)
				mWorkspace.SelectTrack(hit.lane->track);
			else if (!mSpace.GetLanes().Get().empty())
				mFromTrack = mSpace.GetLanes().Get().back().track;
			mToTrack = mFromTrack;
			mToBeat = mFromBeat;
			break;
		case Part::Curve:
			if (const std::optional<CurveLane::Strip> strip = FindStrip(*hit.lane)) {
				mWorkspace.SelectTrack(hit.lane->track);
				mCurves.Press(*strip, at, mods);
			}
			break;
		case Part::None:
			break;
		}
	}

	void LaneView::PressClip(ClipID clip, KeyMod mods) {
		const Project& project = mDocument.Get();
		const bool selected = mWorkspace.clips.Contains(clip);
		if (HasFlag(mods, KeyMod::Shift)) {
			const ClipPlace focus = find::ClipByID(project, mWorkspace.clips.GetFocus());
			const ClipPlace target = find::ClipByID(project, clip);
			if (!focus) {
				mWorkspace.SelectClips(project, {clip});
				return;
			}
			const TempoMap& tempo = mStudio.GetTempo();
			const f64 from = std::min(focus.clip->start, target.clip->start);
			const f64 to = std::max(clips::GetEnd(*focus.clip, tempo), clips::GetEnd(*target.clip, tempo));
			mWorkspace.SelectClips(project, screen::FindClips(project, mSpace.GetLanes(), focus.track->id, target.track->id, from, to), focus.clip->id);
		} else if (!selected) {
			std::vector<ClipID> clips = HasFlag(mods, KeyMod::Ctrl) ? mWorkspace.clips.Get() : std::vector<ClipID>();
			clips.push_back(clip);
			mWorkspace.SelectClips(project, std::move(clips), clip);
		} else {
			mWorkspace.SelectClips(project, mWorkspace.clips.Get(), clip);
			mAfter = HasFlag(mods, KeyMod::Ctrl) ? After::Toggle : After::Collapse;
		}
	}

	void LaneView::MoveHand(Vec2 at) {
		if (mHand == Part::None)
			return;
		if (mHand == Part::Curve) {
			mCurves.Drag(at, GetMods(), mTime);
			return;
		}
		if (mHand == Part::Bar || mHand == Part::BarStart || mHand == Part::BarEnd || mHand == Part::SideBar) {
			MoveBar(at);
			return;
		}
		if (!mMoved && std::hypot(at.x - mFrom.x, at.y - mFrom.y) < kThreshold)
			return;
		if (!mMoved && mHand == Part::Clip)
			mCarried = ClipDrag(mDocument.Get(), mWorkspace.clips.Get(), mGrabbed);
		mMoved = true;

		const f64 step = GetStep(!HasFlag(GetMods(), KeyMod::Shift));
		const f64 beats = mTime.ToBeat(at.x) - mFromBeat;
		ProjectView& view = mDocument.view;
		switch (mHand) {
		case Part::Ruler: {
			const f64 to = grid::Snap(ToBeat(at.x), step);
			mSession.SetMarker(std::min(mFromBeat, to));
			view.selectionEnd = std::max(mFromBeat, to);
			if (view.selectionEnd > view.selectionStart) {
				view.loopStart = view.selectionStart;
				view.loopEnd = view.selectionEnd;
			}
			break;
		}
		case Part::Loop: {
			const f64 start = grid::Snap(mLoopStart + beats, step);
			view.loopStart = start;
			view.loopEnd = start + (mLoopEnd - mLoopStart);
			break;
		}
		case Part::LoopStart:
		case Part::LoopEnd: {
			const f64 shortest = std::max(step, clips::kMinLength);
			if (mHand == Part::LoopStart)
				view.loopStart = std::clamp(grid::Snap(mLoopStart + beats, step), 0.0, std::max(mLoopEnd - shortest, 0.0));
			else
				view.loopEnd = std::max(grid::Snap(mLoopEnd + beats, step), mLoopStart + shortest);
			break;
		}
		case Part::Clip: {
			const Lane* over = mSpace.GetLanes().Nearest(at.y - mSpace.GetTop() + view.scrollY);
			mCarried.MoveTo(mDocument.Get(), mSpace.GetLanes(), beats, step, over ? over->track : mFromTrack);
			break;
		}
		case Part::ClipStart:
		case Part::ClipEnd:
			mDocument.Drag(this, "Resize Clips", [&](Draft& draft) { screen::ResizeClips(draft, mWorkspace.clips.Get(), mGrabbed, mHand == Part::ClipStart, beats, step); });
			break;
		case Part::FadeIn:
		case Part::FadeOut:
			mDocument.Drag(this, mHand == Part::FadeIn ? "Fade In" : "Fade Out", [&](Draft& draft) {
				edits::EditAudioClips(draft, mWorkspace.clips.Get(), [&](AudioClip& audio, const Clip&) {
					f64& fade = mHand == Part::FadeIn ? audio.fadeIn : audio.fadeOut;
					fade = std::max(fade + (mHand == Part::FadeIn ? beats : -beats), 0.0);
				});
			});
			break;
		case Part::Lane: {
			const Lane* to = mSpace.GetLanes().Nearest(at.y - mSpace.GetTop() + view.scrollY);
			if (!to || !mSpace.GetLanes().Find(mFromTrack))
				break;
			mToTrack = to->track;
			mToBeat = grid::Snap(ToBeat(at.x), step);
			const f64 from = grid::Snap(mFromBeat, step);
			std::vector<ClipID> clips = mBefore;
			if (from != mToBeat) {
				const std::vector<ClipID> found = screen::FindClips(mDocument.Get(), mSpace.GetLanes(), mFromTrack, mToTrack, from, mToBeat);
				clips.insert(clips.end(), found.begin(), found.end());
			}
			mWorkspace.clips.Set(std::move(clips));
			mWorkspace.notes.Clear();
			break;
		}
		default:
			break;
		}
	}

	void LaneView::MoveBar(Vec2 at) {
		if (mHand == Part::SideBar) {
			mSpace.Scroll(mDocument.view, MakeSideBar().ToPosition(at.y + mThumb) - mDocument.view.scrollY);
			return;
		}
		if (mEngine.IsPlaying())
			mPreferences.follow = false;
		if (mHand == Part::Bar) {
			ScrollTo(MakeBar().ToPosition(at.x + mThumb));
			return;
		}
		const f64 beats = (at.x - mFrom.x) / std::max(GetWidth() - 4.0f, 1.0f) * mHeldEnd;
		const f64 shown = GetTimeWidth() / mHeldTime.pixelsPerBeat;
		const f64 length = std::max(shown + (mHand == Part::BarStart ? -beats : beats), 0.01);
		TimeView time = mHeldTime;
		time.Zoom(mHand == Part::BarStart ? GetTimeWidth() : 0.0, shown / length, 10.0, 5000.0);
		SetTime(time);
	}

	void LaneView::OnRelease() {
		const Part hand = std::exchange(mHand, Part::None);
		const bool moved = std::exchange(mMoved, false);
		const Project& project = mDocument.Get();
		if (mDocument.GetDragOwner() == this)
			mDocument.EndDrag();
		if (hand == Part::Curve) {
			mCurves.Release();
		} else if (hand == Part::Ruler && !moved) {
			if (mEngine.IsPlaying())
				mEngine.Seek(mDocument.view.selectionStart);
		} else if (hand == Part::Clip && moved) {
			if (!mCarried.HasMoved())
				return;
			const bool copy = HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Alt);
			const std::vector<ClipID> landed = mDocument.Apply(copy ? "Copy Clips" : "Move Clips", [&](Draft& draft) { return mCarried.Drop(draft, copy); });
			mWorkspace.SelectClips(mDocument.Get(), landed, mGrabbed);
		} else if (!moved && mAfter == After::Collapse) {
			mWorkspace.SelectClips(project, {mGrabbed});
		} else if (!moved && mAfter == After::Toggle) {
			mWorkspace.clips.Toggle(mGrabbed);
		}
	}

	bool LaneView::Cancel() {
		if (mHand == Part::None)
			return false;
		if (mHand == Part::Curve)
			mCurves.Cancel();
		else if (mDocument.GetDragOwner() == this)
			mDocument.CancelDrag();
		mHand = Part::None;
		mMoved = false;
		mAfter = After::Nothing;
		return true;
	}

	void LaneView::OnDoubleClick(Vec2 at) {
		const Hit hit = Find(at);
		switch (hit.part) {
		case Part::Clip:
		case Part::ClipStart:
		case Part::ClipEnd:
			mWorkspace.panel = Workspace::Panel::Clip;
			mPreferences.panelOpen = true;
			break;
		case Part::Loop:
			mDocument.view.loopEnabled = !mDocument.view.loopEnabled;
			break;
		case Part::Curve:
			if (const std::optional<CurveLane::Strip> strip = FindStrip(*hit.lane))
				mCurves.DoubleClick(*strip, at);
			break;
		case Part::Lane:
			if (hit.lane)
				AddClip(hit.lane->track, grid::SnapDown(ToBeat(at.x), mStudio.GetStep()));
			break;
		case Part::Bar:
			SetTime({0.0, std::clamp(GetTimeWidth() / std::max(mContent, 16.0), 10.0, 5000.0)});
			break;
		default:
			break;
		}
	}

	bool LaneView::OnDragOver(Vec2 at) {
		const Lane* lane = mSpace.At(at.y);
		return !mDrops.Describe(lane ? lane->track : TrackID()).empty();
	}

	void LaneView::OnDrop(Vec2 at) {
		const Lane* lane = mSpace.At(at.y);
		mDrops.Drop(lane ? lane->track : TrackID(), grid::Snap(ToBeat(at.x), mStudio.GetStep()));
	}

	void LaneView::OnRightClick(Vec2 at) {
		const Hit hit = Find(at);
		if (hit.clip) {
			if (!mWorkspace.clips.Contains(hit.clip))
				mWorkspace.SelectClips(mDocument.Get(), {hit.clip});
			mWorkspace.area = Area::Arrangement;
			OpenClipMenu(hit.clip);
		} else if (hit.part == Part::Curve) {
			if (const std::optional<CurveLane::Strip> strip = FindStrip(*hit.lane))
				mCurves.OpenMenu(*strip, at);
		} else if (hit.part == Part::Lane) {
			mWorkspace.area = Area::Arrangement;
			if (hit.lane)
				mWorkspace.SelectTrack(hit.lane->track);
			OpenLaneMenu(hit.lane, grid::SnapDown(ToBeat(at.x), mStudio.GetStep()));
		} else if (hit.part == Part::Ruler || hit.part == Part::Loop || hit.part == Part::LoopStart || hit.part == Part::LoopEnd) {
			mStudio.OpenMenu(mLife, {mStudio.MakeItem(Command::ToggleLoop), mStudio.MakeItem(Command::LoopSelection), mStudio.MakeItem(Command::ToggleFollow, true), mStudio.MakeItem(Command::ToggleMetronome)});
		}
	}

	void LaneView::OpenLaneMenu(const Lane* lane, f64 beat) {
		std::vector<ui::Widgets::MenuItem> items;
		const TrackID track = lane ? lane->track : TrackID();
		const Track* target = find::TrackByID(mDocument.Get(), track);
		if (target && edits::AcceptsClips(*target)) {
			ui::Widgets::MenuItem add;
			add.label = "Add MIDI Clip Here";
			add.onSelect = [this, track, beat] { AddClip(track, beat); };
			items.push_back(std::move(add));
			ui::Widgets::MenuItem paste;
			paste.label = "Paste Here";
			paste.enabled = !mWorkspace.copiedClips.items.empty();
			paste.onSelect = [this, track, beat] { Paste(track, beat); };
			items.push_back(std::move(paste));
		}
		items.push_back(mStudio.MakeItem(Command::AddTrack, !items.empty()));
		if (target)
			items.push_back(mStudio.MakeItem(Command::RenderTrack));
		mStudio.OpenMenu(mLife, std::move(items));
	}

	void LaneView::SaveNotes() {
		const ClipPlace place = find::ClipByID(mDocument.Get(), mWorkspace.clips.GetFocus());
		if (!place || mStudio.GetFlow().IsBusy())
			return;
		FileDialog::Settings settings;
		settings.kind = FileDialog::Kind::Save;
		settings.title = "Save as MIDI File";
		settings.filters = {{"MIDI files", "*.mid"}};
		settings.name = place.clip->name;
		settings.extension = "mid";
		settings.folder = mDocument.GetPath().parent_path();
		const std::string data = WriteMIDIFile(edits::CollectNotes(mDocument.Get(), mWorkspace.clips.Get()), place.clip->name, mDocument.Get().bpm);
		mStudio.GetFlow().GetFiles().Open(mStudio.GetNativeWindow(), std::move(settings), mLife.Guard([this, data](const std::filesystem::path& path) { mStudio.Report(WriteFileAtomic(path, data)); }));
	}

	void LaneView::OpenClipMenu(ClipID id) {
		const Project& project = mDocument.Get();
		const Clip& clip = *find::ClipByID(project, id).clip;
		std::vector<ui::Widgets::MenuItem> items;
		if (mWorkspace.clips.GetCount() > 1) {
			ui::Widgets::MenuItem count;
			count.label = std::format("{} clips", mWorkspace.clips.GetCount());
			count.enabled = false;
			items.push_back(std::move(count));
		}
		for (const Command command : {Command::Cut, Command::Copy, Command::Duplicate, Command::Delete})
			items.push_back(mStudio.MakeItem(command, command == Command::Cut && !items.empty()));
		items.push_back(mStudio.MakeItem(Command::SplitClips, true));
		items.push_back(mStudio.MakeItem(Command::Rename));
		items.push_back(mStudio.MakeItem(Command::ToggleActive));
		items.back().label = clip.enabled ? "Turn Off" : "Turn On";
		bool audio = false;
		bool linked = false;
		for (const ClipID other : mWorkspace.clips.Get()) {
			const ClipPlace place = find::ClipByID(project, other);
			audio |= place && place.clip->GetAudio();
			linked |= place && place.clip->GetMIDI() && find::CountSequenceUsers(project, place.clip->GetMIDI()->sequence) > 1;
		}
		if (audio) {
			ui::Widgets::MenuItem reverse;
			reverse.label = "Reverse";
			reverse.onSelect = [this] {
				mDocument.Apply("Reverse Clips", [&](Draft& draft) { edits::ReverseClips(draft, mWorkspace.clips.Get()); });
			};
			items.push_back(std::move(reverse));
		}
		if (linked) {
			ui::Widgets::MenuItem unique;
			unique.label = "Make Unique";
			unique.onSelect = [this] {
				mDocument.Apply("Make Unique", [&](Draft& draft) { edits::MakeClipsUnique(draft, mWorkspace.clips.Get()); });
			};
			items.push_back(std::move(unique));
		}
		ui::Widgets::MenuItem edit;
		edit.label = clip.GetMIDI() ? "Edit Notes" : "Edit Sound";
		edit.separatorBefore = true;
		edit.onSelect = [this] {
			mWorkspace.panel = Workspace::Panel::Clip;
			mPreferences.panelOpen = true;
		};
		items.push_back(std::move(edit));
		if (clip.GetMIDI()) {
			ui::Widgets::MenuItem save;
			save.label = "Save as MIDI File...";
			save.onSelect = [this] { SaveNotes(); };
			items.push_back(std::move(save));
		}
		mStudio.OpenMenu(mLife, std::move(items));
	}

	void LaneView::AddClip(TrackID id, f64 beat) {
		const Track* track = find::TrackByID(mDocument.Get(), id);
		if (!track || !edits::AcceptsClips(*track))
			return;
		const ClipID clip = mDocument.Apply("Add Clip", [&](Draft& draft) { return edits::AddMIDIClip(draft, id, beat, std::max(kNewClip, mDocument.Get().signature.GetBeatsPerBar()), track->name); });
		mWorkspace.SelectClips(mDocument.Get(), {clip});
		mWorkspace.area = Area::Arrangement;
	}

	void LaneView::Paste(TrackID track, f64 beat) {
		const std::vector<ClipID> clips = mDocument.Apply("Paste Clips", [&](Draft& draft) { return edits::PasteClips(draft, mWorkspace.copiedClips, track, beat); });
		if (clips.empty()) {
			mStudio.Say("These clips don't fit on that track");
			return;
		}
		mWorkspace.SelectClips(mDocument.Get(), clips);
		mWorkspace.area = Area::Arrangement;
	}

	void LaneView::RenameClips() {
		const ClipPlace place = find::ClipByID(mDocument.Get(), mWorkspace.clips.GetFocus());
		const Lane* lane = place ? mSpace.Find(place.track->id) : nullptr;
		if (!lane)
			return;
		RevealClip();
		constexpr f32 kWidth = 160.0f;
		const f32 x = std::clamp(ToX(place.clip->start), 0.0f, std::max(GetWidth() - kWidth, 0.0f));
		mStudio.GetEntry().Open(GetElement(), {x, (f32)mSpace.GetY(*lane), kWidth, theme::kControlHeight}, place.clip->name, mLife.Guard([this, clips = mWorkspace.clips.Get()](std::string_view name) {
			mDocument.Apply("Rename Clips", [&](Draft& draft) { edits::SetClipNames(draft, clips, std::string(name)); });
		}));
	}

	bool LaneView::CanRun(Command command) const {
		const Project& project = mDocument.Get();
		const Track* track = find::TrackByID(project, mWorkspace.GetTrack(project));
		const bool selected = !mWorkspace.clips.IsEmpty();
		switch (command) {
		case Command::Cut:
		case Command::Copy:
		case Command::Duplicate:
		case Command::Delete:
		case Command::Rename:
		case Command::ToggleActive:
			return selected;
		case Command::Cancel:
			return selected || mHand != Part::None;
		case Command::Paste:
			return !mWorkspace.copiedClips.items.empty() && track && edits::AcceptsClips(*track);
		case Command::AddClip:
			return track && edits::AcceptsClips(*track);
		case Command::SelectAll:
			return mContent > 0.0;
		case Command::SplitClips:
			return std::ranges::any_of(mWorkspace.clips.Get(), [&](ClipID id) {
				const ClipPlace place = find::ClipByID(project, id);
				const f64 beat = mDocument.view.selectionStart;
				return place && place.clip->start < beat - curves::kBeatEpsilon && clips::GetEnd(*place.clip, mStudio.GetTempo()) > beat + curves::kBeatEpsilon;
			});
		default:
			return false;
		}
	}

	void LaneView::Run(Command command) {
		const Project& project = mDocument.Get();
		const TrackID track = mWorkspace.GetTrack(project);
		const f64 marker = mDocument.view.selectionStart;
		const std::vector<ClipID> ids = mWorkspace.clips.Get();
		switch (command) {
		case Command::Cut:
			mWorkspace.copiedClips = edits::CopyClips(project, ids);
			mDocument.Apply("Cut Clips", [&](Draft& draft) { edits::DeleteClips(draft, ids); });
			break;
		case Command::Copy:
			mWorkspace.copiedClips = edits::CopyClips(project, ids);
			break;
		case Command::Paste:
			Paste(track, marker);
			break;
		case Command::Duplicate:
			mWorkspace.SelectClips(mDocument.Get(), mDocument.Apply("Duplicate Clips", [&](Draft& draft) { return edits::DuplicateClips(draft, ids); }));
			RevealClip();
			break;
		case Command::Delete:
			mDocument.Apply("Delete Clips", [&](Draft& draft) { edits::DeleteClips(draft, ids); });
			break;
		case Command::Rename:
			RenameClips();
			break;
		case Command::ToggleActive: {
			const ClipPlace focus = find::ClipByID(project, mWorkspace.clips.GetFocus());
			const bool enabled = focus && !focus.clip->enabled;
			mDocument.Apply(enabled ? "Turn Clips On" : "Turn Clips Off", [&](Draft& draft) { edits::SetClipsEnabled(draft, ids, enabled); });
			break;
		}
		case Command::SelectAll: {
			std::vector<ClipID> all;
			find::ForEachTrack(project.tracks, [&](const Track& lane, u32) {
				for (const Ref<Clip>& clip : lane.clips)
					all.push_back(clip->id);
			});
			mWorkspace.clips.Set(std::move(all), mWorkspace.clips.GetFocus());
			break;
		}
		case Command::Cancel:
			if (!Cancel())
				mWorkspace.clips.Clear();
			break;
		case Command::AddClip:
			AddClip(track, marker);
			break;
		case Command::SplitClips: {
			const ClipID focus = mWorkspace.clips.GetFocus();
			const std::vector<ClipID> halves = mDocument.Apply("Split Clips", [&](Draft& draft) { return edits::SplitClips(draft, ids, marker); });
			std::vector<ClipID> both = ids;
			both.insert(both.end(), halves.begin(), halves.end());
			mWorkspace.SelectClips(mDocument.Get(), std::move(both), focus);
			break;
		}
		default:
			break;
		}
	}
}
