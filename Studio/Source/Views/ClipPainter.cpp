#include "Views/ClipPainter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>

namespace daw {
	void ClipPainter::Begin() {
		std::erase_if(mWaves, [](auto& entry) { return ++entry.second.age > 300; });
		const ClipPlace focus = find::ClipByID(mDocument.Get(), mWorkspace.clips.GetFocus());
		mShown = focus && focus.clip->GetMIDI() ? focus.clip->GetMIDI()->sequence : SequenceID();
		if (mDocument.GetRef() == mCounted)
			return;
		mCounted = mDocument.GetRef();
		mUsers.clear();
		find::ForEachTrack(mCounted->tracks, [&](const Track& track, u32) {
			for (const Ref<Clip>& clip : track.clips) {
				if (const MIDIClip* midi = clip->GetMIDI())
					++mUsers[midi->sequence];
			}
		});
	}

	void ClipPainter::Draw(Painter& painter, const Ref<Clip>& clip, const Look& look) {
		const ui::Rect clipArea = painter.GetClip();
		const f64 left = std::max(look.left, (f64)clipArea.x - 4.0);
		const f64 right = std::min(std::max(look.right, look.left + 1.0), (f64)(clipArea.x + clipArea.w) + 4.0);
		if (right <= left)
			return;
		const ui::Rect area((f32)left, look.top, (f32)(right - left), look.height);
		painter.PushClip(area);

		const Paint paint = clip->enabled ? look.paint : theme::kClipDisabled;
		const f32 strip = HasStrip(look.height) ? kStrip : 0.0f;
		painter.Fill(area, Mix(theme::kLane, paint, look.selected ? theme::kClipTintSelected : theme::kClipTint));
		const ui::Rect body(area.x, look.top + strip, area.w, look.height - strip - painter.GetPixel());
		const Paint content = WithAlpha(Mix(paint, theme::kClipText, clip->enabled ? 0.3f : 0.1f), clip->enabled ? 0.92f : 0.45f);
		if (clip->GetMIDI())
			DrawNotes(painter, *clip, look, body, content);
		else
			DrawWave(painter, clip, look, body, content);

		const Paint title = look.selected || look.held ? Mix(paint, theme::kText, look.held ? 0.45f : 0.22f) : paint;
		const u32 users = clip->GetMIDI() ? mUsers[clip->GetMIDI()->sequence] : 1;
		f32 badge = 0.0f;
		if (users > 1 && look.right - look.left > 36.0)
			badge = 13.0f;
		const f32 from = std::max((f32)std::max(look.left, -1000.0), 0.0f) + 4.0f;
		const f32 to = (f32)right - 3.0f - badge;
		const TextLook text = {.size = theme::kFontCaption, .paint = clip->enabled ? ReadableOn(title) : theme::kClipTextDim};
		if (strip > 0.0f) {
			painter.Fill({area.x, look.top, area.w, strip}, title);
			if (to - from > 6.0f)
				painter.Text({from, look.top, to - from, strip}, clip->name, text);
			if (badge > 0.0f)
				painter.Icon(Icon::Link, (f32)right - 9.0f, look.top + strip / 2.0f, 11.0f, text.paint);
		} else if (look.height >= theme::kFontCaption + 2.0f && to - from > 12.0f) {
			const f32 width = std::min(painter.Measure(clip->name, text).x + 6.0f, to - from);
			painter.Fill({from - 3.0f, look.top + 1.0f, width, look.height - 2.0f}, WithAlpha(title, 0.8f));
			painter.Text({from, look.top, width - 3.0f, look.height}, clip->name, text);
		}

		const ui::Rect frame((f32)std::max(look.left, left - 10.0), look.top, 0.0f, look.height);
		const f32 frameWidth = (f32)std::min(std::max(look.right, look.left + 1.0), right + 10.0) - frame.x;
		const ui::Rect whole(frame.x, frame.y, frameWidth, frame.h);
		const bool sibling = users > 1 && clip->GetMIDI()->sequence == mShown;
		painter.Frame(whole, look.selected ? theme::kSelectionStroke : sibling ? theme::kClipLinked : theme::kClipBorder);
		if (look.focused && whole.w > 4.0f)
			painter.Frame({whole.x + 1.0f, whole.y + 1.0f, whole.w - 2.0f, whole.h - 2.0f}, theme::kAccent);
		if (look.faded)
			painter.Fill(area, WithAlpha(theme::kLane, 0.6f));
		painter.PopClip();
	}

	void ClipPainter::DrawNotes(Painter& painter, const Clip& clip, const Look& look, const ui::Rect& body, Paint paint) {
		const MIDIClip& midi = *clip.GetMIDI();
		const Sequence* sequence = find::SequenceByID(mDocument.Get(), midi.sequence);
		if (!sequence || sequence->notes.empty() || body.h < 4.0f)
			return;
		const auto [lowest, highest] = std::ranges::minmax(sequence->notes, {}, &Note::pitch);
		constexpr f32 kMostHeight = 6.0f;
		const f32 rows = (f32)(highest.pitch - lowest.pitch + 1);
		const f32 room = body.h - 4.0f;
		const f32 height = std::min(room / rows, kMostHeight);
		const f32 top = body.y + 2.0f + (room - height * rows) / 2.0f;
		const f32 drawn = std::max(height - (height > 3.0f ? 1.0f : 0.0f), painter.GetPixel());

		struct Run {
			f32 from = 0.0f;
			f32 to = -1.0f;
		};
		std::array<Run, 128> runs;
		const auto flush = [&](u32 pitch) {
			const Run& run = runs[pitch];
			if (run.to > run.from)
				painter.Fill({run.from, top + (f32)(highest.pitch - pitch) * height, run.to - run.from, drawn}, paint);
		};
		const f64 first = look.left - midi.offset * look.pixelsPerBeat;
		const f32 pixel = painter.GetPixel();
		for (const Note& note : sequence->notes) {
			if (note.start < midi.offset - 1e-9 || note.start >= midi.offset + midi.length)
				continue;
			const f64 x0 = first + note.start * look.pixelsPerBeat;
			if (x0 > body.x + body.w)
				break;
			const f64 x1 = first + std::min(note.GetEnd(), midi.offset + midi.length) * look.pixelsPerBeat;
			if (x1 < body.x)
				continue;
			const f32 from = (f32)std::max(x0, (f64)body.x);
			const f32 to = std::max((f32)std::min(x1, (f64)(body.x + body.w)) - (x1 - x0 > 4.0 ? 1.0f : 0.0f), from + pixel);
			Run& run = runs[note.pitch];
			if (from > run.to + pixel) {
				flush(note.pitch);
				run = {from, to};
			} else {
				run.to = std::max(run.to, to);
			}
		}
		for (u32 pitch = lowest.pitch; pitch <= highest.pitch; ++pitch)
			flush(pitch);
	}

	const ClipPainter::Wave& ClipPainter::GetWave(const Ref<Clip>& clip, const Ref<Sample>& sample, f64 pixelsPerBeat, i64 first, i64 last) {
		Wave& wave = mWaves[clip->id];
		wave.age = 0;
		const u32 tempo = mStudio.GetTempoRevision();
		if (wave.clip == clip && wave.sample == sample && wave.pixelsPerBeat == pixelsPerBeat && wave.tempo == tempo && first >= wave.first && last <= wave.first + (i64)wave.columns[0].size())
			return wave;

		const f64 length = clips::GetLength(*clip, mStudio.GetTempo());
		const i64 margin = (last - first) / 2 + 64;
		wave.first = std::max(first - margin, (i64)0);
		last = std::min(last + margin, (i64)std::ceil(length * pixelsPerBeat));
		wave.clip = clip;
		wave.sample = sample;
		wave.pixelsPerBeat = pixelsPerBeat;
		wave.tempo = tempo;

		const AudioClip& audio = *clip->GetAudio();
		const usize count = (usize)std::max(last - wave.first, (i64)0);
		const u32 channels = sample->IsStereo() ? 2 : 1;
		wave.columns[0].assign(count, {});
		wave.columns[1].assign(channels == 2 ? count : 0, {});
		const f32 gain = std::pow(10.0f, audio.gainDb / 20.0f);
		const f64 frames = (f64)sample->GetFrames();
		const auto frameAt = [&](i64 column) {
			const f64 beat = std::min((f64)column / pixelsPerBeat, length);
			const f64 at = (audio.offset + clips::GetFileSeconds(audio, mStudio.GetTempo(), clip->start, clip->start + beat)) * sample->rate;
			return audio.reversed ? frames - at : at;
		};
		f64 from = frameAt(wave.first);
		for (usize i = 0; i < count; ++i) {
			const f64 to = frameAt(wave.first + (i64)i + 1);
			const f64 beat = ((f64)(wave.first + (i64)i) + 0.5) / pixelsPerBeat;
			f32 level = gain;
			if (audio.fadeIn > 0.0)
				level *= (f32)std::clamp(beat / audio.fadeIn, 0.0, 1.0);
			if (audio.fadeOut > 0.0)
				level *= (f32)std::clamp((length - beat) / audio.fadeOut, 0.0, 1.0);
			for (u32 channel = 0; channel < channels; ++channel) {
				const Peak peak = sample->peaks.Get(channel, channel == 0 ? sample->GetLeft() : sample->GetRight(), std::min(from, to), std::max(from, to));
				wave.columns[channel][i] = {std::max(peak.low * level, -1.0f), std::min(peak.high * level, 1.0f)};
			}
			from = to;
		}
		return wave;
	}

	void ClipPainter::DrawWave(Painter& painter, const Ref<Clip>& clip, const Look& look, const ui::Rect& body, Paint paint) {
		const AudioClip& audio = *clip->GetAudio();
		const SampleStore::Entry& entry = mSession.GetSamples().Request(audio.path);
		if (entry.state != SampleStore::State::Ready) {
			const bool missing = entry.state == SampleStore::State::Missing;
			const std::string text = missing ? std::format("{} is missing", std::filesystem::path(audio.path).filename().string()) : "Loading";
			const f32 from = std::max(body.x, 0.0f) + 4.0f;
			painter.Text({from, body.y, body.x + body.w - from - 4.0f, body.h}, text, {.size = theme::kFontCaption, .paint = missing ? theme::kDanger : theme::kClipTextDim});
			return;
		}
		const f32 pixel = painter.GetPixel();
		const f64 start = std::round(look.left / pixel);
		const i64 first = std::max((i64)(body.x / pixel - start) - 1, (i64)0);
		const i64 last = std::min((i64)std::ceil((body.x + body.w) / pixel - start) + 1, (i64)std::ceil((look.right - look.left) / pixel));
		if (last > first && body.h > 2.0f) {
			const Wave& wave = GetWave(clip, entry.sample, look.pixelsPerBeat / pixel, first, last);
			const bool two = !wave.columns[1].empty();
			constexpr f32 kStereoHeight = 72.0f;
			const u32 lanes = two && body.h >= kStereoHeight ? 2 : 1;
			const f32 height = body.h / (f32)lanes;
			for (u32 lane = 0; lane < lanes; ++lane) {
				const f32 middle = body.y + height * ((f32)lane + 0.5f);
				const f32 half = height * 0.5f - 1.0f;
				f32 runX = 0.0f;
				f32 runWidth = 0.0f;
				f32 runTop = 0.0f;
				f32 runBottom = 0.0f;
				for (i64 column = first; column < last; ++column) {
					const usize i = (usize)(column - wave.first);
					if (i >= wave.columns[0].size())
						break;
					Peak peak = wave.columns[lane][i];
					if (lanes == 1 && two)
						peak.Add(wave.columns[1][i]);
					f32 top = middle - peak.high * half;
					f32 bottom = middle - peak.low * half;
					if (bottom - top < pixel) {
						top = (top + bottom - pixel) * 0.5f;
						bottom = top + pixel;
					}
					const f32 x = (f32)((start + (f64)column) * pixel);
					if (runWidth > 0.0f && std::abs(top - runTop) < pixel * 0.3f && std::abs(bottom - runBottom) < pixel * 0.3f) {
						runWidth += pixel;
						continue;
					}
					if (runWidth > 0.0f)
						painter.Column(runX, runWidth, runTop, runBottom, paint);
					runX = x;
					runWidth = pixel;
					runTop = top;
					runBottom = bottom;
				}
				if (runWidth > 0.0f)
					painter.Column(runX, runWidth, runTop, runBottom, paint);
			}
		}

		const Paint line = WithAlpha(theme::kText, 0.7f);
		const f32 in = (f32)std::clamp(look.left + audio.fadeIn * look.pixelsPerBeat, -10000.0, 100000.0);
		const f32 out = (f32)std::clamp(look.right - audio.fadeOut * look.pixelsPerBeat, -10000.0, 100000.0);
		const f32 left = (f32)std::clamp(look.left, -10000.0, 100000.0);
		const f32 right = (f32)std::clamp(look.right, -10000.0, 100000.0);
		if (audio.fadeIn > 0.0)
			painter.Line(Vec2(left, body.y + body.h), Vec2(in, body.y), 1.0f, line);
		if (audio.fadeOut > 0.0)
			painter.Line(Vec2(out, body.y), Vec2(right, body.y + body.h), 1.0f, line);
		if (look.handles) {
			painter.Fill({in, body.y, 6.0f, 6.0f}, theme::kText);
			painter.Fill({out - 6.0f, body.y, 6.0f, 6.0f}, theme::kText);
		}
	}
}
