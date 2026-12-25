#include "Build.h"
#include "Input/LiveKeys.h"
#include "Screen/ClipDrag.h"
#include "Screen/CurveView.h"
#include "Screen/ExportRange.h"
#include "Screen/LaneSpace.h"
#include "Screen/Selection.h"
#include "Screen/LogAxis.h"
#include "Screen/TimeView.h"
#include "Session/Document.h"

#include <gtest/gtest.h>

#include <format>

namespace daw::test {
	namespace {
		struct ScreenTest : ::testing::Test {
			Document document;
			TrackID first, group, low, high, last;
			ClipID a, b, c;

			ScreenTest() {
				document.Apply("Test", [&](Draft& draft) {
					first = edits::AddTrack(draft, {}, "First");
					low = edits::AddTrack(draft, {}, "Low");
					high = edits::AddTrack(draft, {}, "High");
					last = edits::AddTrack(draft, {}, "Last");
					group = edits::GroupTracks(draft, {low, high});
					a = edits::AddMIDIClip(draft, first, 0.0, 4.0, "A");
					b = edits::AddMIDIClip(draft, low, 2.0, 2.0, "B");
					c = edits::AddMIDIClip(draft, high, 8.0, 4.0, "C");
				});
			}
			const Project& Get() { return document.Get(); }
			LaneLayout GetLanes() { return LaneLayout(Get(), document.view, {}); }
			std::string Describe(const ClipDrag& drag) {
				std::string text;
				for (const ClipDrag::Item& item : drag.GetItems())
					text += std::format("{} {} {}|", find::ClipByID(Get(), item.clip).clip->name, find::TrackByID(Get(), item.track)->name, item.start);
				return text;
			}
			std::string DescribeClips() {
				const TempoMap tempo = MakeTempoMap(Get());
				std::string text;
				find::ForEachTrack(Get().tracks, [&](const Track& track, u32) {
					for (const Ref<Clip>& clip : track.clips)
						text += std::format("{} {} {}-{}|", track.name, clip->name, clip->start, clips::GetEnd(*clip, tempo));
				});
				return text;
			}
		};
	}

	TEST(SelectionTest, KeepsFocusWhileNotEmpty) {
		Selection<ClipID> selection;
		const ClipID a = ClipID::New(), b = ClipID::New(), c = ClipID::New();
		selection.Select(a);
		selection.Toggle(b);
		selection.Toggle(c);
		EXPECT_EQ(selection.Get(), (std::vector{a, b, c}));
		EXPECT_EQ(selection.GetFocus(), c);
		selection.Toggle(c);
		EXPECT_EQ(selection.GetFocus(), b);
		selection.Focus(a);
		selection.Prune([&](ClipID id) { return id != a; });
		EXPECT_EQ(selection.Get(), std::vector{b});
		EXPECT_EQ(selection.GetFocus(), b);
		selection.Set({a, c}, b);
		EXPECT_EQ(selection.GetFocus(), a);
		selection.Select({});
		EXPECT_TRUE(selection.IsEmpty());
		EXPECT_FALSE(selection.GetFocus());
	}

	TEST_F(ScreenTest, LanesFollowTrackTree) {
		LaneLayout lanes = GetLanes();
		ASSERT_EQ(lanes.Get().size(), 5u);
		EXPECT_EQ(lanes.Get()[1].track, group);
		EXPECT_TRUE(lanes.Get()[1].group);
		EXPECT_EQ(lanes.Get()[2].depth, 1u);
		EXPECT_EQ(lanes.GetHeight(), 400.0);
		EXPECT_EQ(lanes.At(0.0)->track, first);
		EXPECT_EQ(lanes.At(79.9)->track, first);
		EXPECT_EQ(lanes.At(80.0)->track, group);
		EXPECT_EQ(lanes.At(400.0), nullptr);
		EXPECT_EQ(lanes.At(-1.0), nullptr);
		EXPECT_EQ(lanes.Nearest(1000.0)->track, last);

		document.view.tracks[group].folded = true;
		document.view.tracks[first].folded = true;
		document.view.tracks[last].height = 100.0f;
		document.view.tracks[last].automation = true;
		lanes = GetLanes();
		ASSERT_EQ(lanes.Get().size(), 3u);
		EXPECT_EQ(lanes.Find(low), nullptr);
		EXPECT_EQ(lanes.Find(group)->top, 22.0);
		EXPECT_EQ(lanes.Find(group)->height, 80.0);
		EXPECT_EQ(lanes.Find(last)->GetBottom(), 22.0 + 80.0 + 100.0 + 64.0);
		document.view.tracks[last].folded = true;
		EXPECT_EQ(GetLanes().Find(last)->automation, 0.0);
	}

	TEST_F(ScreenTest, BoxSelectsOverlaps) {
		const LaneLayout lanes = GetLanes();
		EXPECT_EQ(screen::FindClips(Get(), lanes, first, last, 0.0, 100.0), (std::vector{a, b, c}));
		EXPECT_EQ(screen::FindClips(Get(), lanes, high, first, 8.0, 4.0), std::vector<ClipID>());
		EXPECT_EQ(screen::FindClips(Get(), lanes, high, low, 8.5, 3.5), (std::vector{b, c}));
		document.view.tracks[group].folded = true;
		EXPECT_EQ(screen::FindClips(Get(), GetLanes(), first, last, 0.0, 100.0), std::vector{a});
		EXPECT_EQ(screen::FindClips(Get(), GetLanes(), first, high, 0.0, 100.0), std::vector{a});
		EXPECT_EQ(screen::FindClips(Get(), GetLanes(), TrackID::New(), last, 0.0, 100.0), std::vector<ClipID>());
		document.Apply("Remove", [&](Draft& draft) { edits::RemoveTracks(draft, {low}); });
		EXPECT_EQ(screen::FindClips(Get(), lanes, first, last, 0.0, 100.0), (std::vector{a, c}));
	}

	TEST_F(ScreenTest, BlockMovesTogether) {
		const LaneLayout lanes = GetLanes();
		ClipDrag drag(Get(), {b, c}, c);
		EXPECT_FALSE(drag.HasMoved());
		drag.MoveTo(Get(), lanes, 1.3, 1.0, high);
		EXPECT_EQ(Describe(drag), "B Low 3|C High 9|");
		drag.MoveTo(Get(), lanes, -6.0, 1.0, high);
		EXPECT_EQ(Describe(drag), "B Low 0|C High 6|");
		drag.MoveTo(Get(), lanes, 0.25, 0.0, high);
		EXPECT_EQ(Describe(drag), "B Low 2.25|C High 8.25|");
		drag.MoveTo(Get(), lanes, 0.0, 1.0, last);
		EXPECT_EQ(Describe(drag), "B High 2|C Last 8|");
		EXPECT_TRUE(drag.HasMoved());
		drag.MoveTo(Get(), lanes, 0.0, 1.0, low);
		EXPECT_EQ(Describe(drag), "B High 2|C Last 8|");

		const usize step = document.GetHistory().GetIndex();
		document.Apply("Move", [&](Draft& draft) { return drag.Drop(draft, false); });
		EXPECT_EQ(DescribeClips(), "First A 0-4|High B 2-4|Last C 8-12|");
		EXPECT_EQ(document.GetHistory().GetIndex(), step + 1);
	}

	TEST_F(ScreenTest, CopyKeepsOriginals) {
		ClipDrag drag(Get(), {a}, a);
		drag.MoveTo(Get(), GetLanes(), 5.0, 1.0, last);
		const edits::ClipIDs landed = document.Apply("Copy", [&](Draft& draft) { return drag.Drop(draft, true); });
		ASSERT_EQ(landed.size(), 1u);
		EXPECT_NE(landed[0], a);
		EXPECT_EQ(DescribeClips(), "First A 0-4|Low B 2-4|High C 8-12|Last A 5-9|");
	}

	TEST_F(ScreenTest, EdgesFollowGrabbedClip) {
		document.Drag(this, "Resize", [&](Draft& draft) { screen::ResizeClips(draft, {a, c}, a, false, 1.2, 1.0); });
		EXPECT_EQ(DescribeClips(), "First A 0-5|Low B 2-4|High C 8-13|");
		document.Drag(this, "Resize", [&](Draft& draft) { screen::ResizeClips(draft, {a, b}, b, false, -10.0, 1.0); });
		EXPECT_EQ(DescribeClips(), "First A 0-1|Low B 2-3|High C 8-12|");
		document.Drag(this, "Resize", [&](Draft& draft) { screen::ResizeClips(draft, {c}, c, true, 1.6, 0.5); });
		EXPECT_EQ(DescribeClips(), "First A 0-4|Low B 2-4|High C 9.5-12|");
		document.EndDrag();
	}

	TEST(CurveViewTest, HitTest) {
		CurveView view;
		view.spec.minimum = 0.0;
		view.spec.maximum = 10.0;
		view.beat = 4.0;
		view.pixelsPerBeat = 50.0;
		view.top = 100.0;
		view.height = 100.0;
		EXPECT_EQ(view.ToX(6.0), 100.0);
		EXPECT_EQ(view.ToY(10.0), 100.0);
		EXPECT_EQ(view.ToValue(150.0), 5.0);
		EXPECT_EQ(view.ToValue(1000.0), 0.0);

		using Kind = CurveHit::Kind;
		const auto hit = [&](const std::vector<CurvePoint>& points, f64 x, f64 y) { return screen::HitCurve(points, 2.0, view, x, y); };
		EXPECT_EQ(hit({}, 77.0, 185.0).kind, Kind::Line);
		EXPECT_EQ(hit({}, 77.0, 150.0).kind, Kind::None);
		const std::vector<CurvePoint> points = {{{}, 5.0, 0.0}, {{}, 7.0, 10.0, 0.5f}, {{}, 7.0, 2.0}, {{}, 8.0, 2.0}};
		EXPECT_EQ(hit(points, 52.0, 195.0).kind, Kind::Point);
		EXPECT_EQ(hit(points, 52.0, 195.0).index, 0u);
		EXPECT_EQ(hit(points, 150.0, 104.0).index, 1u);
		EXPECT_EQ(hit(points, 150.0, 178.0).index, 2u);
		EXPECT_EQ(hit(points, 100.0, 150.0).kind, Kind::Tension);
		EXPECT_EQ(hit(points, 100.0, 150.0).index, 0u);
		EXPECT_EQ(hit(points, 75.0, 180.0).kind, Kind::Line);
		EXPECT_EQ(hit(points, 75.0, 120.0).kind, Kind::None);
		f64 x = 0.0, y = 0.0;
		EXPECT_FALSE(screen::FindHandle(points, view, 1, x, y));
		EXPECT_FALSE(screen::FindHandle(points, view, 2, x, y));
		EXPECT_FALSE(screen::FindHandle(points, view, 3, x, y));
	}

	TEST(CurveViewTest, NearestIsHit) {
		CurveView view;
		view.pixelsPerBeat = 16.0;
		view.height = 100.0;
		const std::vector<CurvePoint> points = {{{}, 1.0, 0.5}, {{}, 2.0, 0.4}, {{}, 3.0, 0.5}};
		f64 x = 0.0, y = 0.0;
		ASSERT_TRUE(screen::FindHandle(points, view, 0, x, y));
		EXPECT_EQ(screen::HitCurve(points, 0.0, view, x, y).kind, CurveHit::Kind::Tension);
		for (f64 way = -3.0; way <= 3.0; way += 0.5)
			EXPECT_EQ(screen::HitCurve(points, 0.0, view, view.ToX(2.0) + way, view.ToY(0.4)).index, 1u) << way;
	}

	TEST(CurveViewTest, SteppedLineIsHitWhereDrawn) {
		CurveView view;
		view.spec.unit = ParamUnit::Switch;
		view.height = 100.0;
		const std::vector<CurvePoint> points = {{{}, 0.0, 0.0}, {{}, 4.0, 1.0}};
		EXPECT_EQ(screen::HitCurve(points, 0.0, view, view.ToX(1.6), 98.0).kind, CurveHit::Kind::Line);
		EXPECT_EQ(screen::HitCurve(points, 0.0, view, view.ToX(1.6), 60.0).kind, CurveHit::Kind::None);
		EXPECT_EQ(screen::HitCurve(points, 0.0, view, view.ToX(2.4), 2.0).kind, CurveHit::Kind::Line);
	}

	TEST(LiveKeysTest, KeyEndsStartedNote) {
		LiveKeys keys;
		EXPECT_EQ(keys.Press('A'), 48);
		EXPECT_EQ(keys.Press('A'), std::nullopt);
		EXPECT_EQ(keys.Press('P'), 63);
		EXPECT_EQ(keys.Press('Q'), std::nullopt);
		keys.ShiftOctave(1);
		EXPECT_EQ(keys.Release('A'), 48);
		EXPECT_EQ(keys.Release('A'), std::nullopt);
		EXPECT_EQ(keys.Press('A'), 60);
		EXPECT_EQ(keys.ReleaseAll(), (std::vector<u8>{60, 63}));
		EXPECT_TRUE(keys.ReleaseAll().empty());
		keys.ShiftOctave(100);
		EXPECT_EQ(keys.Press('G'), (LiveKeys::kMaxOctave + 1) * 12 + 7);
		EXPECT_EQ(keys.Press('O'), 121);
		keys.ShiftVelocity(1);
		EXPECT_EQ(keys.GetVelocity(), 120);
		keys.ShiftVelocity(1);
		EXPECT_EQ(keys.GetVelocity(), 127);
		keys.ShiftVelocity(-100);
		EXPECT_EQ(keys.GetVelocity(), 1);
	}

	TEST_F(ScreenTest, AutomationLaneDefaultsToVolume) {
		const auto shown = [&](TrackID track) { return screen::GetShownParam(Get(), document.view, track); };
		EXPECT_EQ(shown(first), (ParamRef{first, (ParamKey)MixerParam::Volume, {}}));
		document.view.tracks[first].shown = {first, (ParamKey)MixerParam::Pan, "Pan"};
		EXPECT_EQ(shown(first).key, (ParamKey)MixerParam::Pan);
		document.view.tracks[first].shown = {DeviceID::New(), 3, "Drive"};
		EXPECT_EQ(shown(first), (ParamRef{first, (ParamKey)MixerParam::Volume, {}}));
		document.view.tracks[first].shown = {last, (ParamKey)MixerParam::Pan, "Pan"};
		EXPECT_EQ(shown(first), (ParamRef{first, (ParamKey)MixerParam::Volume, {}}));
		const Ref<Device> rack = MakeDevice("Rack");
		document.Apply("Test", [&](Draft& draft) { edits::InsertDevice(draft, first, 0, rack); });
		const ParamRef pan = {rack->GetRack()->chains.front()->id, (ParamKey)MixerParam::Pan, "Pan"};
		document.view.tracks[first].shown = pan;
		EXPECT_EQ(shown(first), pan);
	}

	TEST_F(ScreenTest, MasterIsBelowLanes) {
		LaneSpace space({.ruler = 30.0, .master = 60.0, .footer = 10.0, .spare = 50.0});
		space.Update(Get(), document.view, 300.0);
		const TrackID master = Get().master->id;
		EXPECT_EQ(space.GetBottom(), 230.0);
		EXPECT_EQ(space.GetRange(), 250.0);
		EXPECT_EQ(space.At(29.0), nullptr);
		EXPECT_EQ(space.At(30.0)->track, first);
		EXPECT_EQ(space.At(229.0)->track, low);
		EXPECT_EQ(space.At(230.0)->track, master);
		EXPECT_EQ(space.At(290.0), nullptr);

		space.Scroll(document.view, 90.0);
		EXPECT_EQ(space.At(30.0)->track, group);
		EXPECT_EQ(space.GetY(*space.Find(low)), 30.0 + 160.0 - 90.0);
		EXPECT_EQ(space.GetY(space.GetMaster()), 230.0);
		space.Scroll(document.view, 1000.0);
		EXPECT_EQ(document.view.scrollY, 250.0);
		EXPECT_EQ(space.At(229.0), nullptr);
		space.Scroll(document.view, -1000.0);
		EXPECT_EQ(document.view.scrollY, 0.0);
	}

	TEST_F(ScreenTest, ScrollsToTrack) {
		LaneSpace space({.ruler = 30.0, .master = 60.0, .footer = 10.0, .spare = 50.0});
		space.Update(Get(), document.view, 300.0);
		space.Reveal(document.view, group);
		EXPECT_EQ(document.view.scrollY, 0.0);
		space.Reveal(document.view, last);
		EXPECT_EQ(document.view.scrollY, 200.0);
		space.Reveal(document.view, group);
		EXPECT_EQ(document.view.scrollY, 80.0);
		document.view.scrollY = 250.0;
		document.view.tracks[group].folded = true;
		document.view.tracks[Get().master->id].automation = true;
		space.Update(Get(), document.view, 300.0);
		EXPECT_EQ(space.GetBottom(), 166.0);
		EXPECT_EQ(document.view.scrollY, 240.0 + 50.0 - 136.0);
	}

	TEST(LogAxisTest, EqualStepsMultiply) {
		const LogAxis axis = {10.0, 10000.0, 100.0, 300.0};
		EXPECT_DOUBLE_EQ(axis.ToPosition(10.0), 100.0);
		EXPECT_NEAR(axis.ToPosition(100.0), 200.0, 1e-9);
		EXPECT_NEAR(axis.ToValue(300.0), 1000.0, 1e-9);
		EXPECT_NEAR(axis.ToValue(axis.ToPosition(4321.0)), 4321.0, 1e-6);

		const std::vector<AxisTick> ticks = screen::GetTicks({30.0, 2000.0, 0.0, 1.0});
		std::string text;
		for (const AxisTick& tick : ticks)
			text += (tick.main ? "*" : "") + screen::FormatTick(tick.value) + " ";
		EXPECT_EQ(text, "30 40 50 60 70 80 90 *100 200 300 400 500 600 700 800 900 *1k 2k ");
	}

	TEST(TimeViewTest, ZoomKeepsMousePosition) {
		TimeView view = {8.0, 60.0};
		view.Zoom(300.0, 1.5, 10.0, 5000.0);
		EXPECT_DOUBLE_EQ(view.pixelsPerBeat, 90.0);
		EXPECT_NEAR(view.ToBeat(300.0), 13.0, 1e-9);
		view = {0.5, 60.0};
		view.Zoom(300.0, 0.1, 10.0, 5000.0);
		EXPECT_DOUBLE_EQ(view.pixelsPerBeat, 10.0);
		EXPECT_EQ(view.beat, 0.0);
	}

	TEST(TimeViewTest, ViewFollowsPlayhead) {
		const TimeView view = {10.0, 50.0};
		EXPECT_EQ(view.Follow(15.0, 1000.0, false), 10.0);
		EXPECT_EQ(view.Follow(30.5, 1000.0, false), 30.0);
		EXPECT_EQ(view.Follow(4.0, 1000.0, false), 2.0);
		EXPECT_EQ(view.Follow(100.0, 1000.0, false), 98.0);
		EXPECT_EQ(view.Follow(35.0, 1000.0, true), 25.0);
		EXPECT_EQ(view.Follow(3.0, 1000.0, true), 0.0);
	}

	TEST(TimeViewTest, RevealScrollsMinimally) {
		const TimeView view = {10.0, 50.0};
		EXPECT_EQ(view.Reveal(12.0, 16.0, 1000.0), 10.0);
		EXPECT_EQ(view.Reveal(28.0, 32.0, 1000.0), 12.0);
		EXPECT_EQ(view.Reveal(4.0, 8.0, 1000.0), 4.0);
		EXPECT_EQ(view.Reveal(12.0, 60.0, 1000.0), 12.0);
		EXPECT_EQ(screen::GetEdgeSpeed(50.0, 100.0), 0.0);
		EXPECT_LT(screen::GetEdgeSpeed(-10.0, 100.0), 0.0);
		EXPECT_GT(screen::GetEdgeSpeed(130.0, 100.0), screen::GetEdgeSpeed(110.0, 100.0));
	}

	namespace {
		std::string DescribeTicks(const TimeView& view, f64 width, f64 step, const TimeSignature& signature) {
			std::string text;
			for (const GridTick& tick : screen::GetTicks(view, width, step, signature))
				text += std::format("{}{}{} ", tick.mark == grid::Mark::Bar ? "[" : "", tick.beat, tick.mark == grid::Mark::Bar ? "]" : "");
			return text;
		}
	}

	TEST(TimeViewTest, TicksMatchGridAndBars) {
		EXPECT_EQ(DescribeTicks({4.0, 50.0}, 200.0, 1.0, {3, 4}), "4 5 7 8 [3] [6] ");
		EXPECT_EQ(DescribeTicks({0.0, 4.0}, 16.0, 0.25, {4, 4}), "2 [0] [4] ");
		EXPECT_EQ(DescribeTicks({0.0, 10.0}, 160.0, 8.0, {4, 4}), "[0] [8] [16] ");
		EXPECT_EQ(DescribeTicks({0.0, 10.0}, 60.0, 4.0, {3, 4}), "4 [0] [3] [6] ");
	}

	TEST(TimeViewTest, FarViewHasFewTicks) {
		for (const f64 beat : {1e15, 1e16, 1e18, 1e300})
			EXPECT_LT(screen::GetTicks({beat, 60.0}, 1000.0, 0.25, {4, 4}).size(), 500u) << beat;
	}

	TEST(TimeViewTest, LabelPrecisionFollowsZoom) {
		const TimeSignature waltz = {3, 4};
		EXPECT_EQ(screen::FormatLabel(6.0, waltz), "3");
		EXPECT_EQ(screen::FormatLabel(7.0, waltz), "3.2");
		EXPECT_EQ(screen::FormatLabel(7.5, waltz), "3.2.3");
		EXPECT_EQ(screen::GetLabelStep(50.0, waltz), 1.0);
		EXPECT_EQ(screen::GetLabelStep(20.0, waltz), 3.0);
		EXPECT_EQ(screen::GetLabelStep(5000.0, waltz), 0.25);
	}

	TEST(TimeViewTest, RulerTicksDivideLabelsAndBars) {
		const auto isWhole = [](f64 value) { return std::abs(value - std::round(value)) < 1e-9; };
		for (const TimeSignature signature : {TimeSignature{4, 4}, TimeSignature{3, 4}, TimeSignature{5, 4}, TimeSignature{6, 8}, TimeSignature{7, 8}, TimeSignature{5, 16}}) {
			for (f64 zoom = 0.5; zoom < 6000.0; zoom *= 1.3) {
				const f64 tick = screen::GetTickStep(zoom, signature);
				const f64 label = screen::GetLabelStep(zoom, signature);
				EXPECT_LE(tick, label) << zoom;
				EXPECT_TRUE(isWhole(label / tick)) << signature.numerator << "/" << signature.denominator << " " << zoom;
				EXPECT_TRUE(isWhole(signature.GetBeatsPerBar() / tick) || isWhole(tick / signature.GetBeatsPerBar())) << signature.numerator << "/" << signature.denominator << " " << zoom;
			}
		}
		EXPECT_EQ(screen::GetTickStep(30.0, {4, 4}), 0.5);
		EXPECT_EQ(screen::GetTickStep(30.0, {3, 4}), 0.5);
	}

	TEST(TimeViewTest, ScrollBarThumbRoundTrips) {
		ScrollBar bar = {.start = 100.0, .length = 400.0, .total = 80.0, .shown = 20.0, .position = 30.0};
		EXPECT_TRUE(bar.IsNeeded());
		EXPECT_EQ(bar.GetThumbLength(), 100.0);
		EXPECT_EQ(bar.GetThumb(), 250.0);
		EXPECT_EQ(bar.ToPosition(250.0), 30.0);
		EXPECT_EQ(bar.ToPosition(1000.0), 60.0);
		bar.total = 100000.0;
		EXPECT_EQ(bar.GetThumbLength(), ScrollBar::kMinThumb);
		EXPECT_NEAR(bar.ToPosition(bar.GetThumb()), 30.0, 1e-6);
		bar.total = 10.0;
		EXPECT_FALSE(bar.IsNeeded());
		EXPECT_EQ(bar.GetThumbLength(), 400.0);
		EXPECT_EQ(bar.ToPosition(300.0), 0.0);
	}

	TEST_F(ScreenTest, ExportRanges) {
		ProjectView& view = document.view;
		view.selectionStart = view.selectionEnd = 6.0;
		EXPECT_EQ(screen::GuessExportRange(view), ExportRange::Song);
		EXPECT_EQ(screen::GetExportSpan(Get(), view, ExportRange::Song).start, 0.0);
		EXPECT_EQ(screen::GetExportSpan(Get(), view, ExportRange::Song).end, 12.0);
		EXPECT_TRUE(screen::GetExportSpan(Get(), view, ExportRange::Selection).IsEmpty());

		view.selectionEnd = 9.0;
		EXPECT_EQ(screen::GuessExportRange(view), ExportRange::Selection);
		EXPECT_EQ(screen::GetExportSpan(Get(), view, ExportRange::Selection).start, 6.0);
		EXPECT_EQ(screen::GetExportSpan(Get(), view, ExportRange::Selection).end, 9.0);
		view.loopStart = 4.0;
		view.loopEnd = 8.0;
		EXPECT_EQ(screen::GetExportSpan(Get(), view, ExportRange::Loop).end, 8.0);
		EXPECT_TRUE(screen::GetExportSpan(*MakeProject(), view, ExportRange::Song).IsEmpty());
	}
}
