#pragma once

#include "App/View.h"
#include "Kit/Painter.h"

#include <unordered_map>
#include <vector>

namespace daw {
	class ClipPainter : View {
	public:
		static constexpr f32 kStrip = theme::kFontCaption + 5.0f;

		explicit ClipPainter(Studio& studio) : View(studio) {}

		struct Look {
			f64 left = 0.0;
			f64 right = 0.0;
			f32 top = 0.0f;
			f32 height = 0.0f;
			f64 pixelsPerBeat = 60.0;
			Paint paint;
			bool selected = false;
			bool focused = false;
			bool held = false;
			bool faded = false;
			bool handles = false;
		};
		void Begin();
		void Draw(Painter& painter, const Ref<Clip>& clip, const Look& look);

		static bool HasStrip(f32 height) { return height >= kStrip * 2.0f; }
	private:
		struct Wave {
			Ref<Clip> clip;
			Ref<Sample> sample;
			f64 pixelsPerBeat = 0.0;
			u32 tempo = 0;
			i64 first = 0;
			std::vector<Peak> columns[2];
			u32 age = 0;
		};
		const Wave& GetWave(const Ref<Clip>& clip, const Ref<Sample>& sample, f64 pixelsPerBeat, i64 first, i64 last);
		void DrawNotes(Painter& painter, const Clip& clip, const Look& look, const ui::Rect& body, Paint paint);
		void DrawWave(Painter& painter, const Ref<Clip>& clip, const Look& look, const ui::Rect& body, Paint paint);

		std::unordered_map<ClipID, Wave> mWaves;
		std::unordered_map<SequenceID, u32> mUsers;
		Ref<Project> mCounted;
		SequenceID mShown;
	};
}
