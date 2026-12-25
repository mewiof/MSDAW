#include "Views/PianoRoll.h"

#include "Model/Pitch.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <format>
#include <span>

namespace daw {
	namespace {
		constexpr f32 kKeys = 42.0f;
		constexpr f32 kRuler = 24.0f;
		constexpr f32 kStrip = 4.0f;
		constexpr f32 kVelocities = 62.0f;
		constexpr f32 kSide = theme::kScrollBar;
		constexpr f32 kEdge = 8.0f;
		constexpr f32 kThreshold = 3.0f;
		constexpr f32 kLowestRow = 6.0f;
		constexpr f32 kHighestRow = 48.0f;
		constexpr Vec2 kMap(150.0f, 84.0f);
		constexpr i32 kPitches = 128;

		std::span<const Note> GetNotes(const Sequence* sequence) {
			return sequence ? std::span<const Note>(sequence->notes) : std::span<const Note>();
		}
	}

	PianoRoll::PianoRoll(Studio& studio, ElementHandle parent) : TimeCanvas(studio, parent, "roll", {.left = kKeys, .right = kSide, .farthest = 8.0, .nearest = 800.0}) {
		mStudio.SetTarget(Area::Notes, this);
	}

	PianoRoll::~PianoRoll() {
		Silence();
		mStudio.SetTarget(Area::Notes, nullptr);
	}

	void PianoRoll::CollectLayers() {
		const Project& project = mDocument.Get();
		const TempoMap& tempo = mStudio.GetTempo();
		mLayers.clear();
		find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips) {
				const MIDIClip* midi = clip->GetMIDI();
				if (midi && mWorkspace.clips.Contains(clip->id))
					mLayers.push_back({clip->id, midi->sequence, clip->name, ToPaint(track.color), clip->start, clips::GetEnd(*clip, tempo), clip->start - midi->offset, clip->id == mWorkspace.clips.GetFocus()});
			}
		});
		std::ranges::stable_sort(mLayers, {}, &Layer::start);
		if (!mLayers.empty() && std::ranges::none_of(mLayers, &Layer::focused))
			mLayers.front().focused = true;
	}

	const PianoRoll::Layer* PianoRoll::GetFocus() const {
		const auto found = std::ranges::find_if(mLayers, &Layer::focused);
		return found != mLayers.end() ? &*found : nullptr;
	}

	const Sequence* PianoRoll::GetSequence() const {
		const Layer* layer = GetFocus();
		return layer ? find::SequenceByID(mDocument.Get(), layer->sequence) : nullptr;
	}

	const Note* PianoRoll::FindNote(NoteID id) const {
		const Sequence* sequence = GetSequence();
		if (!sequence)
			return nullptr;
		const auto found = std::ranges::find(sequence->notes, id, &Note::id);
		return found != sequence->notes.end() ? &*found : nullptr;
	}

	void PianoRoll::FocusClip(ClipID clip) {
		mWorkspace.SelectClips(mDocument.Get(), mWorkspace.clips.Get(), clip);
		mCentered = clip;
	}

	GridSetting PianoRoll::GetGrid() const {
		const Layer* layer = GetFocus();
		const auto found = layer ? mDocument.view.clipGrids.find(layer->clip) : mDocument.view.clipGrids.end();
		return found != mDocument.view.clipGrids.end() ? found->second : GridSetting{1, 4, true};
	}

	void PianoRoll::SetGrid(const GridSetting& grid) {
		if (const Layer* layer = GetFocus())
			mDocument.view.clipGrids[layer->clip] = grid;
	}

	f64 PianoRoll::GetStep() const {
		return grid::Step(GetGrid(), mTime.pixelsPerBeat, mDocument.Get().signature);
	}

	void PianoRoll::Update() {
		CollectLayers();
		const Layer* focus = GetFocus();
		if (!focus || GetHeight() <= 0.0f)
			return;
		if (focus->clip != mCentered) {
			mCentered = focus->clip;
			Center();
		}
		ScrollDown(0.0f);
		const ui::Rect area = GetGridArea();
		UpdateTime(area.y, area.y + area.h);
		const Part part = mHand != Part::None ? mHand : IsHovered() ? Find(GetMouse()).part : Part::None;
		SetCursor(GetCursor(part));
	}

	void PianoRoll::Rest() {
		Silence();
		mHand = Part::None;
		mMoved = false;
	}

	void PianoRoll::Center() {
		const Layer& layer = *GetFocus();
		const Sequence* sequence = GetSequence();
		f64 lowest = 127.0;
		f64 highest = 0.0;
		f64 first = layer.end;
		if (sequence) {
			for (const Note& note : sequence->notes) {
				const f64 start = layer.zero + note.start;
				if (start < layer.start || start >= layer.end)
					continue;
				lowest = std::min<f64>(lowest, note.pitch);
				highest = std::max<f64>(highest, note.pitch);
				first = std::min(first, start);
			}
		}
		const bool empty = lowest > highest;
		const f64 middle = empty ? 60.0 : (lowest + highest) / 2.0;
		mScroll = (f32)(127.5 - middle) * mRow - GetGridArea().h / 2.0f;
		ScrollDown(0.0f);
		const f64 length = layer.end - layer.start;
		ScrollTo(length < GetShown() * 0.95 ? layer.start - (GetShown() - length) / 2.0 : (empty ? layer.start : first) - GetShown() * 0.1);
	}

	ui::Rect PianoRoll::GetGridArea() const {
		const f32 below = kSide + (mPreferences.showVelocities ? kVelocities : 0.0f);
		return {kKeys, kRuler, std::max(GetWidth() - kKeys - kSide, 1.0f), std::max(GetHeight() - kRuler - below, 1.0f)};
	}

	ui::Rect PianoRoll::GetMapArea() const {
		const ui::Rect area = GetGridArea();
		return {area.x + area.w - kMap.x - 8.0f, area.y + 8.0f, kMap.x, kMap.y};
	}

	f32 PianoRoll::GetVelocityTop() const {
		const ui::Rect area = GetGridArea();
		return area.y + area.h;
	}

	f32 PianoRoll::ToVelocityY(f64 velocity) const {
		constexpr f32 kPad = 7.0f;
		return GetVelocityTop() + kVelocities - kPad - (f32)(velocity / 127.0) * (kVelocities - kPad * 2.0f);
	}

	f64 PianoRoll::ToSongBeat(f32 x) const {
		return mTime.ToBeat(x - kKeys);
	}

	void PianoRoll::SetTime(const TimeView& time) {
		mTime = time;
		mTime.beat = std::max(mTime.beat, 0.0);
	}

	f64 PianoRoll::GetEnd() const {
		f64 end = 4.0;
		for (const Layer& layer : mLayers)
			end = std::max(end, layer.end);
		return end + GetShown() * 0.5;
	}

	void PianoRoll::ScrollDown(f32 distance) {
		mScroll = std::clamp(mScroll + distance, 0.0f, std::max(mRow * (f32)kPitches - GetGridArea().h, 0.0f));
	}

	ScrollBar PianoRoll::MakeBar() const {
		const f64 room = GetGridArea().w;
		return {kKeys + 2.0, room - 4.0, std::max(GetEnd(), mTime.beat + GetShown()), GetShown(), mTime.beat};
	}

	ScrollBar PianoRoll::MakeSideBar() const {
		const ui::Rect area = GetGridArea();
		return {area.y + 2.0, area.h - 4.0, mRow * (f64)kPitches, area.h, mScroll};
	}

	NoteID PianoRoll::FindStem(f32 x) const {
		constexpr f32 kReach = 6.0f;
		const Layer* layer = GetFocus();
		const Sequence* sequence = GetSequence();
		NoteID nearest;
		f32 best = kReach;
		for (const Note& note : GetNotes(sequence)) {
			const f32 distance = std::abs(ToX(layer->zero + note.start) - x) - (mWorkspace.notes.Contains(note.id) ? 1.0f : 0.0f);
			if (distance < best) {
				best = distance;
				nearest = note.id;
			}
		}
		return nearest;
	}

	PianoRoll::Hit PianoRoll::Find(Vec2 at) const {
		const Layer* focus = GetFocus();
		if (!focus)
			return {};
		const ui::Rect area = GetGridArea();
		if (at.y < kRuler)
			return {at.x >= kKeys ? Part::Ruler : Part::None};
		if (at.y >= GetHeight() - kSide)
			return {Part::Bar};
		if (at.y >= area.y + area.h)
			return {Part::Velocities};
		if (at.x < kKeys)
			return {Part::Keys};
		if (at.x >= area.x + area.w)
			return {Part::SideBar};
		if (mPreferences.showNoteMap && GetMapArea().Contains(at))
			return {Part::Map};

		const f64 beat = ToSongBeat(at.x);
		if (beat < focus->start || beat > focus->end) {
			for (const Layer& layer : mLayers) {
				if (!layer.focused && beat >= layer.start && beat <= layer.end)
					return {Part::Layer, {}, layer.clip};
			}
		}
		const i32 pitch = ToPitch(at.y);
		const Sequence* sequence = GetSequence();
		if (!sequence)
			return {Part::Grid};
		for (auto note = sequence->notes.rbegin(); note != sequence->notes.rend(); ++note) {
			if (note->pitch != pitch)
				continue;
			const f32 left = ToX(focus->zero + note->start);
			const f32 right = std::max(ToX(focus->zero + note->GetEnd()), left + 3.0f);
			if (at.x < left || at.x > right)
				continue;
			const f32 edge = std::min(kEdge, (right - left) / 3.0f);
			return {at.x > right - edge ? Part::NoteEnd : at.x < left + edge * 0.6f && right - left > 14.0f ? Part::NoteStart : Part::Note, note->id};
		}
		return {Part::Grid};
	}

	SystemCursor PianoRoll::GetCursor(Part part) const {
		switch (part) {
		case Part::NoteStart:
		case Part::NoteEnd:
		case Part::Drawn:
			return SystemCursor::ResizeEW;
		case Part::Note:
		case Part::Keys:
		case Part::Layer:
			return SystemCursor::Hand;
		case Part::Velocities:
			return SystemCursor::ResizeNS;
		case Part::Grid:
			return mDrawing ? SystemCursor::Crosshair : SystemCursor::Arrow;
		default:
			return SystemCursor::Arrow;
		}
	}

	void PianoRoll::DrawRows(Painter& painter) {
		const ui::Rect area = GetGridArea();
		const i32 highest = std::min(ToPitch(area.y), kPitches - 1);
		const i32 lowest = std::max(ToPitch(area.y + area.h), 0);
		for (i32 pitch = highest; pitch >= lowest; --pitch) {
			const f32 y = ToY(pitch);
			painter.Fill({area.x, y, area.w, mRow}, IsWhiteKey((u32)pitch) ? theme::kRowWhite : theme::kRowBlack);
			painter.Horizontal(y + mRow - painter.GetPixel(), area.x, area.x + area.w, pitch % 12 == 0 ? theme::kBorder : WithAlpha(theme::kDivider, 0.45f));
		}
	}

	void PianoRoll::DrawLayers(Painter& painter) {
		const ui::Rect area = GetGridArea();
		const auto wash = [&](f64 from, f64 to) {
			const f32 left = std::max(ToX(from), area.x);
			const f32 right = std::min(ToX(to), area.x + area.w);
			if (right > left)
				painter.Fill({left, area.y, right - left, area.h}, WithAlpha(theme::kDeep, 0.42f));
		};
		f64 covered = 0.0;
		for (const Layer& layer : mLayers) {
			if (layer.start > covered)
				wash(covered, layer.start);
			covered = std::max(covered, layer.end);
			if (!layer.focused)
				painter.Fill({ToX(layer.start), area.y, ToX(layer.end) - ToX(layer.start), area.h}, WithAlpha(layer.paint, 0.1f));
		}
		wash(covered, covered + 1e6);

		for (const Layer& layer : mLayers) {
			const Sequence* sequence = layer.focused ? nullptr : find::SequenceByID(mDocument.Get(), layer.sequence);
			for (const Note& note : GetNotes(sequence)) {
				const f32 left = ToX(layer.zero + note.start);
				const f32 right = ToX(layer.zero + note.GetEnd());
				const f32 y = ToY(note.pitch);
				if (right < area.x || left > area.x + area.w || y + mRow < area.y || y > area.y + area.h)
					continue;
				painter.Fill({left, y + 1.0f, std::max(right - left - 1.0f, 1.0f), mRow - 2.0f}, WithAlpha(layer.paint, 0.55f), theme::kRadius);
			}
		}
	}

	void PianoRoll::DrawNotes(Painter& painter) {
		const ui::Rect area = GetGridArea();
		const Layer& layer = *GetFocus();
		const Sequence* sequence = GetSequence();
		if (!sequence)
			return;
		const NoteID under = mHand != Part::None ? mGrabbed : IsHovered() ? Find(GetMouse()).note : NoteID();
		for (const Note& note : sequence->notes) {
			const f32 left = ToX(layer.zero + note.start);
			const f32 right = ToX(layer.zero + note.GetEnd());
			const f32 y = ToY(note.pitch);
			if (right < area.x || left > area.x + area.w || y + mRow < area.y || y > area.y + area.h)
				continue;
			const bool selected = mWorkspace.notes.Contains(note.id);
			Paint paint = selected ? theme::kNoteSelected : Mix(theme::kAccentMuted, theme::kNote, (f32)note.velocity / 127.0f);
			if (note.id == under)
				paint = Mix(paint, theme::kText, mHand == Part::None ? 0.25f : 0.5f);
			const ui::Rect box(left, y + 1.0f, std::max(right - left - 1.0f, 2.0f), mRow - 2.0f);
			painter.Fill(box, paint, theme::kRadius);
			painter.Frame(box, selected ? theme::kText : WithAlpha(theme::kDeep, 0.6f), 1.0f, theme::kRadius);
			if (mRow >= 13.0f && box.w > 24.0f)
				painter.Text({box.x + 4.0f, box.y, box.w - 6.0f, box.h}, GetPitchName(note.pitch), {.size = theme::kFontCaption, .paint = theme::kTextDark});
		}
	}

	void PianoRoll::DrawTop(Painter& painter) {
		const ui::Rect ruler(kKeys, 0.0f, painter.GetWidth() - kKeys, kRuler);
		painter.Fill({0.0f, 0.0f, painter.GetWidth(), kRuler}, theme::kHeader);
		painter.PushClip(ruler);
		DrawRuler(painter, {ruler.x, 0.0f, ruler.w, kRuler});
		const ProjectView& view = mDocument.view;
		if (view.loopEnabled && view.loopEnd > view.loopStart)
			painter.Fill({ToX(view.loopStart), 0.0f, ToX(view.loopEnd) - ToX(view.loopStart), 3.0f}, theme::kAccent);
		for (const Layer& layer : mLayers)
			painter.Fill({ToX(layer.start), kRuler - kStrip, ToX(layer.end) - ToX(layer.start), kStrip}, layer.focused ? layer.paint : WithAlpha(layer.paint, 0.45f));
		painter.PopClip();
	}

	void PianoRoll::DrawKeys(Painter& painter) {
		const ui::Rect area = GetGridArea();
		std::bitset<128> lit = mStudio.GetLive().GetHeld();
		if (mEngine.IsPlaying()) {
			const f64 beat = mEngine.GetBeat();
			for (const Layer& layer : mLayers) {
				const Sequence* sequence = beat >= layer.start && beat < layer.end ? find::SequenceByID(mDocument.Get(), layer.sequence) : nullptr;
				for (const Note& note : GetNotes(sequence)) {
					if (beat >= layer.zero + note.start && beat < layer.zero + note.GetEnd())
						lit.set(note.pitch);
				}
			}
		}
		painter.PushClip({0.0f, area.y, kKeys, area.h});
		painter.Fill({0.0f, area.y, kKeys, area.h}, theme::kKeyWhite);
		const i32 highest = std::min(ToPitch(area.y), kPitches - 1);
		const i32 lowest = std::max(ToPitch(area.y + area.h), 0);
		const i32 under = IsHovered() && GetMouse().x < kKeys ? ToPitch(GetMouse().y) : -1;
		for (i32 pitch = highest; pitch >= lowest; --pitch) {
			const f32 y = ToY(pitch);
			const bool white = IsWhiteKey((u32)pitch);
			const f32 width = white ? kKeys : kKeys * 0.6f;
			if (lit.test((usize)pitch) || pitch == under)
				painter.Fill({0.0f, y, width, mRow}, lit.test((usize)pitch) ? theme::kAccent : Mix(white ? theme::kKeyWhite : theme::kKeyBlack, theme::kAccent, 0.35f));
			else if (!white)
				painter.Fill({0.0f, y, width, mRow}, theme::kKeyBlack);
			if (white && (pitch % 12 == 0 || pitch % 12 == 5))
				painter.Horizontal(y + mRow - painter.GetPixel(), 0.0f, kKeys, WithAlpha(theme::kDeep, 0.5f));
			else if (!white)
				painter.Horizontal(y + mRow / 2.0f, width, kKeys, WithAlpha(theme::kDeep, 0.35f));
			if (pitch % 12 == 0 || (pitch == under && white))
				painter.Text({width - 28.0f, y, 25.0f, mRow}, GetPitchName((u32)pitch), {.size = theme::kFontCaption, .paint = theme::kKeyText}, Align::End);
		}
		painter.PopClip();
		painter.Vertical(kKeys - painter.GetPixel(), area.y, area.y + area.h, theme::kDivider);
	}

	void PianoRoll::DrawVelocities(Painter& painter) {
		const f32 top = GetVelocityTop();
		const ui::Rect lane(0.0f, top, painter.GetWidth(), kVelocities);
		painter.Fill(lane, theme::kWell);
		if (mHand == Part::Velocities)
			painter.Fill(lane, theme::kGhostHover);
		painter.Horizontal(top, 0.0f, lane.w, theme::kDivider);
		painter.Text({5.0f, top + 4.0f, kKeys - 6.0f, 13.0f}, "Vel", {.size = theme::kFontCaption, .paint = theme::kTextMuted});
		painter.PushClip({kKeys, top, lane.w - kKeys - kSide, kVelocities});
		painter.Horizontal(ToVelocityY(127.0), kKeys, lane.w, theme::kGridSub);
		painter.Horizontal(ToVelocityY(64.0), kKeys, lane.w, theme::kGridSub);
		const f32 bottom = ToVelocityY(0.0);
		const auto stem = [&](const Layer& layer, const Note& note, Paint paint, f32 size) {
			const f32 x = ToX(layer.zero + note.start);
			if (x < kKeys - 4.0f || x > lane.w)
				return;
			const f32 y = ToVelocityY(note.velocity);
			painter.Fill({x - 0.75f, y, 1.5f, std::max(bottom - y, 1.0f)}, WithAlpha(paint, 0.75f));
			painter.Disc(x, y, size, paint);
		};
		for (const Layer& layer : mLayers) {
			const Sequence* sequence = layer.focused ? nullptr : find::SequenceByID(mDocument.Get(), layer.sequence);
			for (const Note& note : GetNotes(sequence))
				stem(layer, note, WithAlpha(layer.paint, 0.5f), 2.5f);
		}
		if (const Sequence* sequence = GetSequence()) {
			const NoteID under = mHand == Part::Velocities ? mGrabbed : mHand == Part::None && IsHovered() && GetMouse().y >= top ? FindStem(GetMouse().x) : NoteID();
			for (const bool selected : {false, true}) {
				for (const Note& note : sequence->notes) {
					if (mWorkspace.notes.Contains(note.id) == selected)
						stem(*GetFocus(), note, note.id == under ? theme::kText : selected ? theme::kNoteSelected : theme::kNote, note.id == under ? 4.5f : 3.5f);
				}
			}
		}
		painter.PopClip();
	}

	ui::Rect PianoRoll::GetMapRange() const {
		constexpr f64 kFewestKeys = 36.0;
		f64 start = INFINITY;
		f64 end = 0.0;
		f64 lowest = 127.0;
		f64 highest = 0.0;
		for (const Layer& layer : mLayers) {
			start = std::min(start, layer.start);
			end = std::max(end, layer.end);
			for (const Note& note : GetNotes(find::SequenceByID(mDocument.Get(), layer.sequence))) {
				lowest = std::min<f64>(lowest, note.pitch);
				highest = std::max<f64>(highest, note.pitch);
			}
		}
		if (lowest > highest)
			lowest = highest = 60.0;
		const f64 side = (end - start) * 0.04;
		const f64 keys = std::max(highest - lowest + 9.0, kFewestKeys);
		return {(f32)(start - side), (f32)((lowest + highest + 1.0 - keys) / 2.0), (f32)(end - start + side * 2.0), (f32)keys};
	}

	void PianoRoll::DrawMap(Painter& painter) {
		const ui::Rect map = GetMapArea();
		const ui::Rect range = GetMapRange();
		const f32 across = map.w / range.w;
		const f32 down = map.h / range.h;
		const auto toX = [&](f64 beat) { return map.x + ((f32)beat - range.x) * across; };
		const auto toY = [&](f64 pitch) { return map.y + map.h - ((f32)pitch + 1.0f - range.y) * down; };
		painter.Fill(map, WithAlpha(theme::kOverlay, 0.86f), theme::kRadius);
		painter.PushClip(map);
		for (const Layer& layer : mLayers) {
			for (const Note& note : GetNotes(find::SequenceByID(mDocument.Get(), layer.sequence)))
				painter.Fill({toX(layer.zero + note.start), toY(note.pitch), std::max((f32)note.duration * across, 1.0f), std::max(down, 1.0f)}, layer.focused ? theme::kNote : WithAlpha(layer.paint, 0.8f));
		}
		const ui::Rect shown(toX(mTime.beat), toY(127.0 - mScroll / mRow), (f32)GetShown() * across, GetGridArea().h / mRow * down);
		if (mHand == Part::Map)
			painter.Fill(shown, theme::kSelectionFill);
		painter.Frame(shown, theme::kSelectionStroke);
		painter.PopClip();
		painter.Frame(map, theme::kBorderStrong, 1.0f, theme::kRadius);
	}

	void PianoRoll::Draw(Painter& painter) {
		const Layer* focus = GetFocus();
		painter.Fill(painter.GetArea(), theme::kGround);
		if (!focus)
			return;
		const ui::Rect area = GetGridArea();
		painter.PushClip(area);
		DrawRows(painter);
		DrawGrid(painter, area, GetStep());
		DrawLayers(painter);
		DrawNotes(painter);
		for (const Layer& layer : mLayers) {
			for (const f64 edge : {layer.start, layer.end})
				painter.Fill({ToX(edge) - 1.0f, area.y, 2.0f, area.h}, layer.focused ? theme::kBorderStrong : WithAlpha(theme::kBorderStrong, 0.5f));
		}
		if (mHand == Part::Grid) {
			const f32 left = ToX(std::min(mFromBeat, mToBeat));
			const f32 right = std::max(ToX(std::max(mFromBeat, mToBeat)), left + 1.0f);
			const f32 top = ToY(std::max(mFromPitch, mToPitch));
			const f32 bottom = ToY(std::min(mFromPitch, mToPitch)) + mRow;
			painter.Fill({left, top, right - left, bottom - top}, theme::kSelectionFill);
			painter.Frame({left, top, right - left, bottom - top}, theme::kSelectionStroke);
		}
		painter.PopClip();

		DrawTop(painter);
		DrawKeys(painter);
		if (mPreferences.showVelocities)
			DrawVelocities(painter);
		const f32 below = GetHeight() - kSide;
		DrawFlag(painter, {kKeys, kRuler - 5.0f, area.w, below - kRuler + 5.0f}, mDocument.view.selectionStart, WithAlpha(theme::kAccent, 0.8f), 4.0f);
		DrawPlayhead(painter, {kKeys, kRuler * 0.5f, area.w, below - kRuler * 0.5f});
		if (mPreferences.showNoteMap)
			DrawMap(painter);

		const Vec2 mouse = GetMouse();
		painter.Fill({0.0f, below, painter.GetWidth(), kSide}, theme::kChrome);
		painter.Fill({area.x + area.w, area.y, kSide, below - area.y}, theme::kChrome);
		DrawBar(painter, MakeBar(), false, below, kSide, GetThumbPaint(IsHovered() && mHand == Part::None && mouse.y >= below, mHand == Part::Bar));
		DrawBar(painter, MakeSideBar(), true, area.x + area.w, kSide, GetThumbPaint(IsHovered() && mHand == Part::None && mouse.x >= area.x + area.w && mouse.y < below, mHand == Part::SideBar));

		const auto position = [&](f64 beat) { return grid::FormatPosition(beat, mDocument.Get().signature); };
		std::string plate;
		if (mHand == Part::Velocities) {
			if (const Note* note = FindNote(mGrabbed))
				plate = std::format("{}", note->velocity);
		} else if (mMoved && (mHand == Part::Note || mHand == Part::NoteStart || mHand == Part::NoteEnd || mHand == Part::Drawn)) {
			const Note* note = FindNote(mWorkspace.notes.GetFocus());
			if (note && mHand == Part::Note)
				plate = std::format("{}{}  {}", HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Alt) ? "Copy to " : "", GetPitchName(note->pitch), position(focus->zero + note->start));
			else if (note)
				plate = std::format("{:g} beats", std::round(note->duration * 1000.0) / 1000.0);
		}
		if (!plate.empty())
			DrawPlate(painter, mouse, plate);
	}

	void PianoRoll::Sound(i32 pitch, u8 velocity) {
		if ((!mPreferences.hearNotes && mHand != Part::Keys) || pitch == mSounding)
			return;
		Silence();
		if (pitch < 0 || pitch >= kPitches)
			return;
		mStudio.GetLive().PressNote((u8)pitch, velocity);
		mSounding = pitch;
	}

	void PianoRoll::Silence() {
		if (mSounding >= 0)
			mStudio.GetLive().ReleaseNote((u8)std::exchange(mSounding, -1));
	}

	void PianoRoll::PressNote(NoteID id, KeyMod mods) {
		const Note* note = FindNote(id);
		if (!note)
			return;
		const bool selected = mWorkspace.notes.Contains(id);
		if (!selected) {
			edits::NoteIDs notes = HasAnyFlag(mods, KeyMod::Ctrl | KeyMod::Shift) ? mWorkspace.notes.Get() : edits::NoteIDs();
			notes.push_back(id);
			mWorkspace.notes.Set(std::move(notes), id);
		} else {
			mWorkspace.notes.Focus(id);
			mAfter = HasFlag(mods, KeyMod::Ctrl) ? After::Toggle : mWorkspace.notes.GetCount() > 1 && !HasFlag(mods, KeyMod::Shift) ? After::Collapse : After::Nothing;
		}
		mGrabbed = id;
		mHeld = mWorkspace.notes.Get();
		mGrabbedStart = GetFocus()->zero + note->start;
		mGrabbedEnd = GetFocus()->zero + note->GetEnd();
		mGrabbedPitch = note->pitch;
		mGrabbedVelocity = note->velocity;
	}

	void PianoRoll::OnPress(Vec2 at) {
		const Hit hit = Find(at);
		const KeyMod mods = GetMods();
		const Layer* focus = GetFocus();
		if (!focus)
			return;
		mWorkspace.area = Area::Notes;
		mHand = hit.part;
		mMoved = false;
		mAfter = After::Nothing;
		mGrabbed = {};
		mFrom = at;
		mLast = at;
		mFromBeat = ToSongBeat(at.x);
		mFromPitch = ToPitch(at.y);
		mToBeat = mFromBeat;
		mToPitch = mFromPitch;
		switch (hit.part) {
		case Part::Ruler:
			mSession.SetMarker(std::max(grid::Snap(mFromBeat, GetStep(!HasFlag(mods, KeyMod::Shift))), 0.0));
			break;
		case Part::Keys:
			Sound(mFromPitch, 100);
			break;
		case Part::Layer:
			FocusClip(hit.clip);
			mHand = Part::None;
			break;
		case Part::Map:
			JumpTo(at);
			break;
		case Part::Bar:
		case Part::SideBar: {
			const bool down = hit.part == Part::SideBar;
			const ScrollBar bar = down ? MakeSideBar() : MakeBar();
			mThumb = bar.GetThumb() - (down ? at.y : at.x);
			if (mThumb > 0.0 || mThumb < -bar.GetThumbLength())
				mThumb = -bar.GetThumbLength() * 0.5;
			MoveHand(at);
			break;
		}
		case Part::Velocities:
			mPainted.clear();
			if (mDrawing) {
				PaintVelocities(at);
			} else if (const NoteID note = FindStem(at.x)) {
				if (!mWorkspace.notes.Contains(note))
					mWorkspace.notes.Select(note);
				PressNote(note, KeyMod::Shift);
			}
			break;
		case Part::Note:
		case Part::NoteStart:
		case Part::NoteEnd:
			PressNote(hit.note, mods);
			Sound(mGrabbedPitch, mGrabbedVelocity);
			break;
		case Part::Grid: {
			if (mDrawing) {
				mHand = Part::Drawn;
				mFromBeat = grid::SnapDown(mFromBeat, GetStep(!HasFlag(mods, KeyMod::Shift)));
				mGrabbedPitch = (u8)std::clamp(mFromPitch, 0, kPitches - 1);
				mGrabbedVelocity = mStudio.GetLive().GetKeys().GetVelocity();
				Sound(mGrabbedPitch, mGrabbedVelocity);
				DragNotes(at, 0.0, GetStep());
				break;
			}
			const bool adds = HasAnyFlag(mods, KeyMod::Ctrl | KeyMod::Shift);
			mBefore = adds ? mWorkspace.notes.Get() : edits::NoteIDs();
			if (!adds)
				mWorkspace.notes.Clear();
			break;
		}
		default:
			break;
		}
	}

	void PianoRoll::DragNotes(Vec2 at, f64 beats, f64 step) {
		const Layer layer = *GetFocus();
		edits::NoteIDs picked = mHeld;
		switch (mHand) {
		case Part::Note: {
			const f64 way = grid::Snap(mGrabbedStart + beats, step) - mGrabbedStart;
			const i32 semitones = ToPitch(at.y) - mFromPitch;
			const bool copy = HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Alt);
			mDocument.Drag(this, copy ? "Copy Notes" : "Move Notes", [&](Draft& draft) {
				if (copy) {
					const Sequence& sequence = *find::SequenceByID(draft.Get(), layer.sequence);
					const std::vector<Note> notes = edits::CopyNotes(sequence, mHeld);
					f64 first = INFINITY;
					for (const Note& note : sequence.notes) {
						if (std::ranges::find(mHeld, note.id) != mHeld.end())
							first = std::min(first, note.start);
					}
					picked = edits::PasteNotes(draft, layer.sequence, notes, first);
				}
				edits::MoveNotes(draft, layer.sequence, picked, way, semitones);
			});
			const auto grabbed = std::ranges::find(mHeld, mGrabbed);
			NoteID leading = copy ? NoteID() : *grabbed;
			if (const Sequence* sequence = GetSequence(); copy && sequence) {
				for (const Note& note : sequence->notes) {
					if (std::ranges::find(picked, note.id) != picked.end() && note.pitch == std::clamp((i32)mGrabbedPitch + semitones, 0, kPitches - 1) && std::abs(layer.zero + note.start - mGrabbedStart - way) < 1e-6)
						leading = note.id;
				}
			}
			mWorkspace.notes.Set(picked, leading);
			if (const Note* note = FindNote(leading))
				Sound(note->pitch, mGrabbedVelocity);
			break;
		}
		case Part::NoteStart: {
			const f64 way = grid::Snap(mGrabbedStart + beats, step) - mGrabbedStart;
			mDocument.Drag(this, "Resize Notes", [&](Draft& draft) { edits::ResizeNotesLeft(draft, layer.sequence, mHeld, way, std::max(step, edits::kMinNoteLength)); });
			break;
		}
		case Part::NoteEnd: {
			const f64 way = grid::Snap(mGrabbedEnd + beats, step) - mGrabbedEnd;
			mDocument.Drag(this, "Resize Notes", [&](Draft& draft) { edits::ResizeNotes(draft, layer.sequence, mHeld, way, std::max(step, edits::kMinNoteLength)); });
			break;
		}
		case Part::Drawn: {
			Note note;
			note.start = std::max(mFromBeat - layer.zero, 0.0);
			note.pitch = mGrabbedPitch;
			note.velocity = mGrabbedVelocity;
			const f64 end = step > 0.0 ? grid::SnapDown(ToSongBeat(at.x), step) + step : ToSongBeat(at.x);
			note.duration = std::max(end - mFromBeat, step > 0.0 ? step : GetStep() * 0.25);
			const NoteID added = mDocument.Drag(this, "Draw Note", [&](Draft& draft) { return edits::AddNote(draft, layer.sequence, note); });
			mWorkspace.notes.Select(added);
			mGrabbed = added;
			break;
		}
		default:
			break;
		}
	}

	void PianoRoll::PaintVelocities(Vec2 at) {
		const Sequence* sequence = GetSequence();
		const Layer layer = *GetFocus();
		if (!sequence)
			return;
		const f32 left = std::min(mLast.x, at.x) - 3.0f;
		const f32 right = std::max(mLast.x, at.x) + 3.0f;
		const auto toVelocity = [&](f32 y) { return (u8)std::clamp((ToVelocityY(0.0) - y) / (ToVelocityY(0.0) - ToVelocityY(127.0)) * 127.0f, 1.0f, 127.0f); };
		for (const Note& note : sequence->notes) {
			const f32 x = ToX(layer.zero + note.start);
			if (x < left || x > right)
				continue;
			const f32 part = at.x == mLast.x ? 1.0f : std::clamp((x - mLast.x) / (at.x - mLast.x), 0.0f, 1.0f);
			mPainted[note.id] = toVelocity(mLast.y + (at.y - mLast.y) * part);
			mGrabbed = note.id;
		}
		mLast = at;
		if (!mPainted.empty())
			mDocument.Drag(this, "Draw Velocities", [&](Draft& draft) { edits::SetVelocities(draft, layer.sequence, mPainted); });
	}

	void PianoRoll::JumpTo(Vec2 at) {
		const ui::Rect map = GetMapArea();
		const ui::Rect range = GetMapRange();
		if (mEngine.IsPlaying())
			mPreferences.follow = false;
		ScrollTo(range.x + (at.x - map.x) / map.w * range.w - GetShown() / 2.0);
		const f32 key = range.y + (map.y + map.h - at.y) / map.h * range.h;
		mScroll = ((f32)kPitches - key) * mRow - GetGridArea().h / 2.0f;
		ScrollDown(0.0f);
	}

	bool PianoRoll::IsCarrying() const {
		return mMoved && (mHand == Part::Note || mHand == Part::NoteStart || mHand == Part::NoteEnd || mHand == Part::Grid || mHand == Part::Drawn);
	}

	void PianoRoll::MoveHand(Vec2 at) {
		if (mHand == Part::None || !GetFocus())
			return;
		switch (mHand) {
		case Part::Ruler:
			mSession.SetMarker(std::max(grid::Snap(ToSongBeat(at.x), GetStep(!HasFlag(GetMods(), KeyMod::Shift))), 0.0));
			return;
		case Part::Keys:
			Sound(ToPitch(at.y), 100);
			return;
		case Part::Map:
			JumpTo(at);
			return;
		case Part::Bar:
			if (mEngine.IsPlaying())
				mPreferences.follow = false;
			ScrollTo(MakeBar().ToPosition(at.x + mThumb));
			return;
		case Part::SideBar:
			mScroll = (f32)MakeSideBar().ToPosition(at.y + mThumb);
			ScrollDown(0.0f);
			return;
		default:
			break;
		}
		if (!mMoved && std::hypot(at.x - mFrom.x, at.y - mFrom.y) < kThreshold)
			return;
		mMoved = true;
		if (mHand == Part::Velocities) {
			if (mDrawing) {
				PaintVelocities(at);
			} else if (mGrabbed) {
				const i32 amount = (i32)std::lround((mFrom.y - at.y) / (ToVelocityY(0.0) - ToVelocityY(127.0)) * 127.0f);
				mDocument.Drag(this, "Velocity", [&](Draft& draft) { edits::OffsetVelocity(draft, GetFocus()->sequence, mHeld, amount); });
			}
			return;
		}
		const f64 step = GetStep(!HasFlag(GetMods(), KeyMod::Shift));
		if (mHand != Part::Grid) {
			DragNotes(at, ToSongBeat(at.x) - mFromBeat, step);
			return;
		}
		mToBeat = ToSongBeat(at.x);
		mToPitch = std::clamp(ToPitch(at.y), 0, kPitches - 1);
		const f64 from = std::min(mFromBeat, mToBeat) - GetFocus()->zero;
		const f64 to = std::max(mFromBeat, mToBeat) - GetFocus()->zero;
		edits::NoteIDs notes = mBefore;
		if (const Sequence* sequence = GetSequence()) {
			for (const Note& note : sequence->notes) {
				if (note.start < to && note.GetEnd() > from && note.pitch >= std::min(mFromPitch, mToPitch) && note.pitch <= std::max(mFromPitch, mToPitch))
					notes.push_back(note.id);
			}
		}
		mWorkspace.notes.Set(std::move(notes));
	}

	void PianoRoll::OnRelease() {
		const Part hand = std::exchange(mHand, Part::None);
		const bool moved = std::exchange(mMoved, false);
		Silence();
		if (mDocument.GetDragOwner() == this)
			mDocument.EndDrag();
		if (hand == Part::Ruler && mEngine.IsPlaying())
			mEngine.Seek(mDocument.view.selectionStart);
		if (moved || (hand != Part::Note && hand != Part::NoteStart && hand != Part::NoteEnd))
			return;
		if (mAfter == After::Collapse)
			mWorkspace.notes.Select(mGrabbed);
		else if (mAfter == After::Toggle)
			mWorkspace.notes.Toggle(mGrabbed);
	}

	void PianoRoll::OnDoubleClick(Vec2 at) {
		const Hit hit = Find(at);
		if (hit.part != Part::Grid || mDrawing || !GetFocus())
			return;
		const Layer layer = *GetFocus();
		const f64 step = GetStep();
		Note note;
		note.start = grid::SnapDown(ToSongBeat(at.x), step) - layer.zero;
		note.duration = step;
		note.pitch = (u8)std::clamp(ToPitch(at.y), 0, kPitches - 1);
		note.velocity = mStudio.GetLive().GetKeys().GetVelocity();
		if (note.start < 0.0)
			return;
		mWorkspace.notes.Select(mDocument.Apply("Add Note", [&](Draft& draft) { return edits::AddNote(draft, layer.sequence, note); }));
	}

	bool PianoRoll::OnWheel(Vec2 notches, Vec2 at) {
		const KeyMod mods = GetMods();
		if (!HasFlag(mods, KeyMod::Ctrl) || !HasFlag(mods, KeyMod::Shift))
			return TimeCanvas::OnWheel(notches, at);
		const f32 y = at.y - GetGridArea().y;
		const f32 key = (y + mScroll) / mRow;
		mRow = std::clamp(mRow * std::pow(1.15f, notches.y + notches.x), kLowestRow, kHighestRow);
		mScroll = key * mRow - y;
		ScrollDown(0.0f);
		return true;
	}

	void PianoRoll::OnRightClick(Vec2 at) {
		const Hit hit = Find(at);
		mWorkspace.area = Area::Notes;
		if (hit.note) {
			if (mDrawing) {
				const SequenceID sequence = GetFocus()->sequence;
				mDocument.Apply("Delete Note", [&](Draft& draft) { edits::DeleteNotes(draft, sequence, {hit.note}); });
				return;
			}
			if (!mWorkspace.notes.Contains(hit.note))
				mWorkspace.notes.Select(hit.note);
		} else if (hit.part != Part::Grid) {
			return;
		}
		std::vector<ui::Widgets::MenuItem> items;
		for (const Command command : {Command::Cut, Command::Copy, Command::Paste, Command::Duplicate, Command::Delete, Command::SelectAll})
			items.push_back(mStudio.MakeItem(command));
		items.push_back(mStudio.MakeItem(Command::Quantize, true));
		items.push_back(mStudio.MakeItem(Command::Legato));
		const auto add = [&](const char* label, const char* keys, bool separated, KeyPress press) {
			ui::Widgets::MenuItem item;
			item.label = label;
			item.shortcut = std::string("\u2003") + keys;
			item.enabled = !mWorkspace.notes.IsEmpty();
			item.separatorBefore = separated;
			item.onSelect = [this, press] { PressKey(press); };
			items.push_back(std::move(item));
		};
		add("Octave Up", "Shift+Up", true, {.key = "Up", .shift = true});
		add("Octave Down", "Shift+Down", false, {.key = "Down", .shift = true});
		items.push_back(mStudio.MakeItem(Command::DrawNotes, true));
		mStudio.OpenMenu(mLife, std::move(items));
	}

	bool PianoRoll::PressKey(const KeyPress& press) {
		const bool across = press.key == "Left" || press.key == "Right";
		const bool down = press.key == "Up" || press.key == "Down";
		if ((!across && !down) || press.ctrl || press.alt || mWorkspace.notes.IsEmpty() || !GetFocus())
			return false;
		const SequenceID sequence = GetFocus()->sequence;
		const edits::NoteIDs notes = mWorkspace.notes.Get();
		const f64 step = GetStep();
		// presses for the same notes are 1 undo step
		const auto merge = [&](std::string_view what) {
			usize key = std::hash<SequenceID>()(sequence);
			for (const NoteID note : notes)
				key = key * 31 + std::hash<NoteID>()(note);
			return std::format("{} {}", what, key);
		};
		if (down) {
			const i32 semitones = (press.key == "Up" ? 1 : -1) * (press.shift ? 12 : 1);
			mDocument.Apply("Transpose Notes", [&](Draft& draft) { edits::MoveNotes(draft, sequence, notes, 0.0, semitones); }, merge("transpose"));
		} else if (press.shift) {
			const f64 beats = press.key == "Right" ? step : -step;
			mDocument.Apply("Resize Notes", [&](Draft& draft) { edits::ResizeNotes(draft, sequence, notes, beats, step); }, merge("resize"));
		} else {
			const f64 beats = press.key == "Right" ? step : -step;
			mDocument.Apply("Move Notes", [&](Draft& draft) { edits::MoveNotes(draft, sequence, notes, beats, 0); }, merge("move"));
		}
		return true;
	}

	bool PianoRoll::CanRun(Command command) const {
		if (!GetFocus())
			return false;
		switch (command) {
		case Command::Cut:
		case Command::Copy:
		case Command::Duplicate:
		case Command::Delete:
			return !mWorkspace.notes.IsEmpty();
		case Command::Paste:
			return !mWorkspace.copiedNotes.empty();
		case Command::SelectAll:
		case Command::Quantize:
		case Command::Legato:
		case Command::DrawNotes:
			return true;
		case Command::Cancel:
			return mHand != Part::None || !mWorkspace.notes.IsEmpty();
		default:
			return false;
		}
	}

	void PianoRoll::Run(Command command) {
		const Layer layer = *GetFocus();
		const Sequence* sequence = GetSequence();
		const edits::NoteIDs notes = mWorkspace.notes.Get();
		edits::NoteIDs all;
		for (const Note& note : GetNotes(sequence))
			all.push_back(note.id);
		const edits::NoteIDs& meant = notes.empty() ? all : notes;
		switch (command) {
		case Command::Cut:
		case Command::Copy:
			mWorkspace.copiedNotes = edits::CopyNotes(*sequence, notes);
			if (command == Command::Cut)
				mDocument.Apply("Cut Notes", [&](Draft& draft) { edits::DeleteNotes(draft, layer.sequence, notes); });
			break;
		case Command::Paste: {
			const f64 marker = mDocument.view.selectionStart;
			const f64 beat = (marker >= layer.start && marker < layer.end ? marker : layer.start) - layer.zero;
			mWorkspace.notes.Set(mDocument.Apply("Paste Notes", [&](Draft& draft) { return edits::PasteNotes(draft, layer.sequence, mWorkspace.copiedNotes, beat); }));
			break;
		}
		case Command::Duplicate:
			mWorkspace.notes.Set(mDocument.Apply("Duplicate Notes", [&](Draft& draft) { return edits::DuplicateNotes(draft, layer.sequence, notes, GetStep()); }));
			break;
		case Command::Delete:
			mDocument.Apply("Delete Notes", [&](Draft& draft) { edits::DeleteNotes(draft, layer.sequence, notes); });
			break;
		case Command::SelectAll:
			mWorkspace.notes.Set(std::move(all));
			break;
		case Command::Quantize:
			mDocument.Apply("Quantize", [&](Draft& draft) { edits::QuantizeNotes(draft, layer.sequence, meant, GetStep(), 1.0, -layer.zero); });
			break;
		case Command::Legato:
			mDocument.Apply("Legato", [&](Draft& draft) { edits::MakeLegato(draft, layer.sequence, meant); });
			break;
		case Command::DrawNotes:
			mDrawing = !mDrawing;
			break;
		case Command::Cancel:
			if (mHand != Part::None) {
				if (mDocument.GetDragOwner() == this)
					mDocument.CancelDrag();
				Rest();
			} else {
				mWorkspace.notes.Clear();
			}
			break;
		default:
			break;
		}
	}
}
