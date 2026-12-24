#include "Views/WaveView.h"

#include "Edit/ClipEdits.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kBar = theme::kScrollBar;
		constexpr f32 kEdge = 6.0f;
		constexpr f64 kNearest = 20000.0;
	}

	const Clip* WaveView::GetClip() const {
		const ClipPlace place = find::ClipByID(mDocument.Get(), mClip);
		return place && place.clip->GetAudio() ? place.clip : nullptr;
	}

	void WaveView::Update(ClipID clip) {
		const bool other = clip != mClip;
		mClip = clip;
		const Clip* shown = GetClip();
		if (!shown || GetWidth() <= 1.0f)
			return;
		const SampleStore::Entry& entry = mSession.GetSamples().Request(shown->GetAudio()->path);
		const f64 length = entry.sample ? entry.sample->GetSeconds() : shown->GetAudio()->fileLength;
		if (other || length != mLength) {
			mLength = length;
			ShowAll();
		}
		const Part part = mHand != Part::None ? mHand : IsHovered() ? Find(GetMouse()) : Part::None;
		SetCursor(part == Part::Start || part == Part::End ? SystemCursor::ResizeEW : part == Part::Window ? SystemCursor::Hand : SystemCursor::Arrow);
	}

	void WaveView::ShowAll() {
		mTime = {0.0, std::max(GetWidth(), 1.0f) / std::max(mLength, 0.001)};
	}

	ScrollBar WaveView::MakeBar() const {
		const f64 room = std::max(GetWidth(), 1.0f);
		return {2.0, room - 4.0, std::max(mLength, 0.001), room / mTime.pixelsPerBeat, mTime.beat};
	}

	void WaveView::ScrollTo(f64 seconds) {
		mTime.beat = std::clamp(seconds, 0.0, std::max(mLength - GetWidth() / mTime.pixelsPerBeat, 0.0));
	}

	WaveView::Part WaveView::Find(Vec2 at) const {
		const Clip* clip = GetClip();
		if (!clip)
			return Part::None;
		if (at.y >= GetHeight() - kBar)
			return Part::Bar;
		const AudioClip& audio = *clip->GetAudio();
		const f32 start = ToX(audio.offset);
		const f32 end = ToX(audio.offset + audio.length);
		const f32 reach = std::min(kEdge, std::max((end - start) / 3.0f, 2.0f));
		if (std::abs(at.x - start) < reach)
			return Part::Start;
		if (std::abs(at.x - end) < reach)
			return Part::End;
		return at.x > start && at.x < end ? Part::Window : Part::None;
	}

	void WaveView::Draw(Painter& painter) {
		const ui::Rect area = painter.GetArea();
		const ui::Rect body(0.0f, 0.0f, area.w, area.h - kBar);
		painter.Fill(area, theme::kGraphGround, theme::kRadius);
		const ClipPlace place = find::ClipByID(mDocument.Get(), mClip);
		if (!place || !place.clip->GetAudio())
			return;
		const AudioClip& audio = *place.clip->GetAudio();
		const SampleStore::Entry& entry = mSession.GetSamples().Request(audio.path);
		if (!entry.sample) {
			painter.Text(body, entry.state == SampleStore::State::Missing ? "File not found" : "Loading...", {.paint = theme::kTextDim}, Align::Center);
			return;
		}
		const Sample& sample = *entry.sample;
		painter.PushClip(body);

		const f32 pixel = painter.GetPixel();
		const u32 channels = sample.IsStereo() && body.h > 60.0f ? 2 : 1;
		const f32 lane = body.h / (f32)channels;
		const f64 frames = (f64)sample.GetFrames();
		const f32 gain = std::pow(10.0f, audio.gainDb / 20.0f);
		const Paint bright = Mix(ToPaint(place.track->color), theme::kText, 0.25f);
		const f32 from = ToX(audio.offset);
		const f32 to = ToX(audio.offset + audio.length);
		const auto toFrame = [&](f32 x) {
			const f64 at = mTime.ToBeat(x) * sample.rate;
			return audio.reversed ? frames - at : at;
		};
		for (u32 channel = 0; channel < channels; ++channel) {
			const f32 middle = lane * ((f32)channel + 0.5f);
			painter.Horizontal(middle, 0.0f, body.w, theme::kGridBar);
			for (f32 x = 0.0f; x < body.w; x += pixel) {
				const f64 a = toFrame(x);
				const f64 b = toFrame(x + pixel);
				if (std::max(a, b) <= 0.0 || std::min(a, b) >= frames)
					continue;
				const Peak peak = sample.peaks.Get(channel, channel == 0 ? sample.GetLeft() : sample.GetRight(), std::max(std::min(a, b), 0.0), std::min(std::max(a, b), frames));
				const bool used = x >= from && x < to;
				const f32 level = (used ? gain : 1.0f) * (lane / 2.0f - 2.0f);
				const f32 top = middle - std::min(peak.high * level, lane / 2.0f);
				const f32 bottom = std::max(middle - std::max(peak.low * level, -lane / 2.0f), top + pixel);
				painter.Column(x, pixel, top, bottom, used ? bright : WithAlpha(theme::kTextDim, 0.55f));
			}
		}
		if (audio.warp.enabled && audio.warp.mode == WarpMode::Beats) {
			for (const u32 onset : sample.onsets) {
				const f64 seconds = (audio.reversed ? frames - onset : (f64)onset) / sample.rate;
				const f32 x = ToX(seconds);
				if (x >= 0.0f && x < body.w)
					painter.Fill({x, 0.0f, 1.0f, 6.0f}, theme::kGraphCurve);
			}
		}

		painter.Fill({0.0f, 0.0f, std::max(from, 0.0f), body.h}, WithAlpha(theme::kDeep, 0.4f));
		painter.Fill({std::min(to, body.w), 0.0f, std::max(body.w - to, 0.0f), body.h}, WithAlpha(theme::kDeep, 0.4f));
		const Part part = mHand != Part::None ? mHand : IsHovered() ? Find(GetMouse()) : Part::None;
		painter.Fill({from - 1.0f, 0.0f, 2.0f, body.h}, part == Part::Start ? theme::kAccentHover : theme::kAccent);
		painter.Fill({to - 1.0f, 0.0f, 2.0f, body.h}, part == Part::End ? theme::kAccentHover : theme::kAccent);

		const f64 beat = mEngine.GetBeat();
		if (mEngine.IsPlaying() && beat >= place.clip->start && beat < clips::GetEnd(*place.clip, mStudio.GetTempo())) {
			const f64 seconds = audio.offset + clips::GetFileSeconds(audio, mStudio.GetTempo(), place.clip->start, beat);
			painter.Vertical(ToX(seconds), 0.0f, body.h, theme::kPlayhead);
		}
		painter.PopClip();
		const ScrollBar bar = MakeBar();
		if (bar.shown < bar.total * 0.999)
			painter.Fill({(f32)bar.GetThumb(), body.h + 2.0f, (f32)bar.GetThumbLength(), kBar - 4.0f}, part == Part::Bar ? theme::kPressed : theme::kHover, kBar / 2.0f - 2.0f);
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
		if (IsHovered() && mHand == Part::None && part == Part::Window)
			SetHint("Drag to use another part of the file (ends to resize)");
	}

	void WaveView::OnPress(Vec2 at) {
		mHand = Find(at);
		mFrom = at;
		if (mHand == Part::Bar) {
			const ScrollBar bar = MakeBar();
			mThumb = bar.GetThumb() - at.x;
			if (mThumb > 0.0 || mThumb < -bar.GetThumbLength())
				mThumb = -bar.GetThumbLength() * 0.5;
			ScrollTo(bar.ToPosition(at.x + mThumb));
		}
	}

	void WaveView::OnDrag(Vec2 at) {
		if (mHand == Part::None)
			return;
		if (mHand == Part::Bar) {
			ScrollTo(MakeBar().ToPosition(at.x + mThumb));
			return;
		}
		const f64 seconds = (at.x - mFrom.x) / mTime.pixelsPerBeat;
		const TempoMap& tempo = mStudio.GetTempo();
		mDocument.Drag(this, mHand == Part::Window ? "Slip Clip" : "Resize Clip", [&](Draft& draft) {
			const ClipPlace place = find::ClipByID(draft.Get(), mClip);
			if (!place)
				return;
			const Clip& clip = *place.clip;
			const AudioClip& audio = *clip.GetAudio();
			if (mHand == Part::Window) {
				edits::EditAudioClips(draft, {mClip}, [&](AudioClip& edited, const Clip&) { edited.offset = std::clamp(edited.offset - seconds, 0.0, std::max(mLength - edited.length, 0.0)); });
			} else if (mHand == Part::End) {
				edits::ResizeClipRight(draft, mClip, clips::GetBeatAfter(audio, tempo, clip.start, std::max(audio.length + seconds, 0.0)), clips::kMinLength);
			} else {
				const f64 perBeat = std::max(clips::GetFileSeconds(audio, tempo, clip.start, clip.start + 1.0), 1e-6);
				const f64 beat = seconds > 0.0 ? clips::GetBeatAfter(audio, tempo, clip.start, seconds) : clip.start + seconds / perBeat;
				edits::ResizeClipLeft(draft, mClip, beat, clips::kMinLength);
			}
		});
	}

	void WaveView::OnRelease() {
		mHand = Part::None;
		if (mDocument.GetDragOwner() == this)
			mDocument.EndDrag();
	}

	void WaveView::OnDoubleClick(Vec2) {
		ShowAll();
	}

	bool WaveView::OnWheel(Vec2 notches, Vec2 at) {
		if (HasFlag(GetMods(), KeyMod::Ctrl)) {
			mTime.Zoom(at.x, std::pow(1.15, (f64)notches.y), std::max(GetWidth(), 1.0f) / std::max(mLength, 0.001), kNearest);
			ScrollTo(mTime.beat);
		} else {
			ScrollTo(mTime.beat - (notches.y - notches.x) * 80.0 / mTime.pixelsPerBeat);
		}
		return true;
	}

	void WaveView::OnPan(Vec2 distance) {
		ScrollTo(mTime.beat - distance.x / mTime.pixelsPerBeat);
	}
}
