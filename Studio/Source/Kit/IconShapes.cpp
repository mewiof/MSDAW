#include "Kit/IconShapes.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <vector>

namespace daw {
	namespace {
		struct Point {
			f32 x = 0.0f;
			f32 y = 0.0f;
		};
		using Points = std::vector<Point>;

		constexpr f32 kStroke = 1.5f;

		class Pen {
		public:
			void Polygon(Points points) {
				if (GetArea(points) < 0.0f)
					std::ranges::reverse(points);
				Add(points);
			}
			void Cut(Points points) {
				if (GetArea(points) > 0.0f)
					std::ranges::reverse(points);
				Add(points);
			}

			void Rect(f32 left, f32 top, f32 right, f32 bottom) { Polygon({{left, top}, {right, top}, {right, bottom}, {left, bottom}}); }
			void Frame(f32 left, f32 top, f32 right, f32 bottom, f32 width) {
				Rect(left, top, right, bottom);
				Cut({{left + width, top + width}, {right - width, top + width}, {right - width, bottom - width}, {left + width, bottom - width}});
			}
			void Disc(f32 x, f32 y, f32 radius) { Polygon(MakeArc(x, y, radius, 0.0f, 1.0f, false)); }
			void Ring(f32 x, f32 y, f32 radius, f32 width = kStroke) {
				Disc(x, y, radius + width * 0.5f);
				Cut(MakeArc(x, y, radius - width * 0.5f, 0.0f, 1.0f, false));
			}

			void Line(Point from, Point to, f32 width = kStroke) { Path({from, to}, width); }
			void Path(const Points& points, f32 width = kStroke) {
				const f32 half = width * 0.5f;
				for (usize i = 0; i + 1 < points.size(); ++i) {
					const Point a = points[i];
					const Point b = points[i + 1];
					const f32 length = std::hypot(b.x - a.x, b.y - a.y);
					if (length <= 0.0f)
						continue;
					const Point side{-(b.y - a.y) / length * half, (b.x - a.x) / length * half};
					Polygon({{a.x + side.x, a.y + side.y}, {b.x + side.x, b.y + side.y}, {b.x - side.x, b.y - side.y}, {a.x - side.x, a.y - side.y}});
				}
				for (const Point point : points)
					Disc(point.x, point.y, half);
			}
			void Arc(f32 x, f32 y, f32 radius, f32 from, f32 to, f32 width = kStroke) { Path(MakeArc(x, y, radius, from, to, true), width); }

			std::string Take() { return std::move(mText); }
		private:
			static Points MakeArc(f32 x, f32 y, f32 radius, f32 from, f32 to, bool closed) {
				const u32 steps = std::max(4u, (u32)std::ceil(std::abs(to - from) * 28.0f));
				Points points;
				for (u32 i = 0; i < steps + (closed ? 1 : 0); ++i) {
					const f32 angle = (from + (to - from) * (f32)i / (f32)steps) * 2.0f * std::numbers::pi_v<f32>;
					points.push_back({x + std::cos(angle) * radius, y + std::sin(angle) * radius});
				}
				return points;
			}
			static f32 GetArea(const Points& points) {
				f32 area = 0.0f;
				for (usize i = 0; i < points.size(); ++i) {
					const Point a = points[i];
					const Point b = points[(i + 1) % points.size()];
					area += a.x * b.y - b.x * a.y;
				}
				return area;
			}
			void Add(const Points& points) {
				for (usize i = 0; i < points.size(); ++i)
					mText += std::format("{}{:.3f} {:.3f}", i == 0 ? 'M' : 'L', points[i].x, points[i].y);
				mText += 'Z';
			}

			std::string mText;
		};

		void DrawSheet(Pen& pen) {
			constexpr f32 kLine = 1.2f;
			pen.Path({{9.5f, 2.0f}, {3.5f, 2.0f}, {3.5f, 14.0f}, {12.5f, 14.0f}, {12.5f, 5.0f}, {9.5f, 2.0f}, {9.5f, 5.0f}, {12.5f, 5.0f}}, kLine);
		}

		void DrawSpeaker(Pen& pen) {
			pen.Polygon({{2.0f, 6.0f}, {4.5f, 6.0f}, {8.0f, 3.0f}, {8.0f, 13.0f}, {4.5f, 10.0f}, {2.0f, 10.0f}});
		}

		void DrawNote(Pen& pen, f32 x, f32 y, f32 size) {
			pen.Disc(x, y, 2.1f * size);
			pen.Line({x + 1.6f * size, y}, {x + 1.6f * size, y - 7.6f * size}, 1.2f);
			pen.Path({{x + 1.6f * size, y - 7.6f * size}, {x + 4.8f * size, y - 5.6f * size}}, 1.6f);
		}
	}

	std::string GetIconPath(Icon icon) {
		Pen pen;
		switch (icon) {
		case Icon::None:
		case Icon::Count:
			break;
		case Icon::Bars:
			pen.Rect(2.5f, 8.5f, 4.5f, 13.0f);
			pen.Rect(5.5f, 4.5f, 7.5f, 13.0f);
			pen.Rect(8.5f, 6.5f, 10.5f, 13.0f);
			pen.Rect(11.5f, 10.0f, 13.5f, 13.0f);
			break;
		case Icon::Play:
			pen.Polygon({{4.0f, 2.5f}, {13.5f, 8.0f}, {4.0f, 13.5f}});
			break;
		case Icon::Pause:
			pen.Rect(4.0f, 3.0f, 7.0f, 13.0f);
			pen.Rect(9.0f, 3.0f, 12.0f, 13.0f);
			break;
		case Icon::Stop:
			pen.Rect(3.5f, 3.5f, 12.5f, 12.5f);
			break;
		case Icon::Record:
			pen.Disc(8.0f, 8.0f, 5.0f);
			break;
		case Icon::Loop:
			pen.Path({{3.0f, 8.0f}, {3.0f, 6.5f}, {4.5f, 5.0f}, {11.0f, 5.0f}});
			pen.Polygon({{10.5f, 2.2f}, {14.0f, 5.0f}, {10.5f, 7.8f}});
			pen.Path({{13.0f, 8.0f}, {13.0f, 9.5f}, {11.5f, 11.0f}, {5.0f, 11.0f}});
			pen.Polygon({{5.5f, 8.2f}, {2.0f, 11.0f}, {5.5f, 13.8f}});
			break;
		case Icon::Follow:
			pen.Rect(12.0f, 2.5f, 13.5f, 13.5f);
			pen.Line({2.5f, 8.0f}, {7.5f, 8.0f});
			pen.Polygon({{6.5f, 4.5f}, {10.5f, 8.0f}, {6.5f, 11.5f}});
			break;
		case Icon::Metronome:
			pen.Path({{6.0f, 2.5f}, {10.0f, 2.5f}, {12.5f, 13.5f}, {3.5f, 13.5f}, {6.0f, 2.5f}}, 1.4f);
			pen.Line({8.0f, 11.0f}, {12.5f, 4.0f}, 1.4f);
			pen.Line({4.6f, 11.0f}, {11.4f, 11.0f}, 1.2f);
			break;
		case Icon::Keyboard:
			pen.Frame(1.5f, 4.0f, 14.5f, 12.0f, 1.2f);
			pen.Rect(5.0f, 4.0f, 6.6f, 8.5f);
			pen.Rect(9.4f, 4.0f, 11.0f, 8.5f);
			pen.Rect(5.4f, 8.5f, 6.2f, 12.0f);
			pen.Rect(9.8f, 8.5f, 10.6f, 12.0f);
			break;
		case Icon::Automation:
			pen.Path({{2.5f, 12.0f}, {6.0f, 5.0f}, {10.0f, 9.5f}, {13.5f, 3.5f}}, 1.3f);
			for (const Point at : {Point{2.5f, 12.0f}, Point{6.0f, 5.0f}, Point{10.0f, 9.5f}, Point{13.5f, 3.5f}})
				pen.Disc(at.x, at.y, 1.7f);
			break;
		case Icon::Speaker:
			DrawSpeaker(pen);
			pen.Arc(8.0f, 8.0f, 3.0f, -0.13f, 0.13f, 1.3f);
			pen.Arc(8.0f, 8.0f, 5.6f, -0.14f, 0.14f, 1.3f);
			break;
		case Icon::SpeakerOff:
			DrawSpeaker(pen);
			pen.Line({10.5f, 6.0f}, {14.5f, 10.0f}, 1.4f);
			pen.Line({14.5f, 6.0f}, {10.5f, 10.0f}, 1.4f);
			break;
		case Icon::Headphones:
			pen.Arc(8.0f, 8.5f, 5.2f, 0.5f, 1.0f);
			pen.Rect(1.8f, 8.5f, 4.8f, 13.5f);
			pen.Rect(11.2f, 8.5f, 14.2f, 13.5f);
			break;
		case Icon::Close:
			pen.Line({4.0f, 4.0f}, {12.0f, 12.0f});
			pen.Line({12.0f, 4.0f}, {4.0f, 12.0f});
			break;
		case Icon::Plus:
			pen.Rect(7.25f, 3.0f, 8.75f, 13.0f);
			pen.Rect(3.0f, 7.25f, 13.0f, 8.75f);
			break;
		case Icon::Minus:
			pen.Rect(3.0f, 7.25f, 13.0f, 8.75f);
			break;
		case Icon::More:
			for (const f32 x : {3.5f, 8.0f, 12.5f})
				pen.Disc(x, 8.0f, 1.4f);
			break;
		case Icon::Reset:
			pen.Arc(8.0f, 8.0f, 5.0f, -0.35f, 0.45f);
			pen.Polygon({{1.6f, 4.6f}, {7.4f, 5.4f}, {3.6f, 0.9f}});
			break;
		case Icon::Dice:
			pen.Frame(2.5f, 2.5f, 13.5f, 13.5f, 1.3f);
			for (const Point at : {Point{5.6f, 5.6f}, Point{10.4f, 5.6f}, Point{8.0f, 8.0f}, Point{5.6f, 10.4f}, Point{10.4f, 10.4f}})
				pen.Disc(at.x, at.y, 1.1f);
			break;
		case Icon::Search:
			pen.Ring(6.8f, 6.8f, 4.2f);
			pen.Line({10.0f, 10.0f}, {13.5f, 13.5f}, 1.8f);
			break;
		case Icon::ChevronLeft:
			pen.Path({{10.0f, 3.5f}, {5.5f, 8.0f}, {10.0f, 12.5f}});
			break;
		case Icon::ChevronRight:
			pen.Path({{6.0f, 3.5f}, {10.5f, 8.0f}, {6.0f, 12.5f}});
			break;
		case Icon::ChevronUp:
			pen.Path({{3.5f, 10.0f}, {8.0f, 5.5f}, {12.5f, 10.0f}});
			break;
		case Icon::ChevronDown:
			pen.Path({{3.5f, 6.0f}, {8.0f, 10.5f}, {12.5f, 6.0f}});
			break;
		case Icon::CaretRight:
			pen.Polygon({{5.5f, 3.5f}, {11.5f, 8.0f}, {5.5f, 12.5f}});
			break;
		case Icon::CaretDown:
			pen.Polygon({{3.5f, 5.5f}, {12.5f, 5.5f}, {8.0f, 11.5f}});
			break;
		case Icon::Folder:
			pen.Polygon({{1.5f, 3.0f}, {6.5f, 3.0f}, {8.0f, 4.5f}, {14.5f, 4.5f}, {14.5f, 13.0f}, {1.5f, 13.0f}});
			pen.Cut({{2.7f, 6.2f}, {13.3f, 6.2f}, {13.3f, 7.0f}, {2.7f, 7.0f}});
			break;
		case Icon::AudioFile:
			DrawSheet(pen);
			pen.Line({5.8f, 9.4f}, {5.8f, 10.6f}, 1.1f);
			pen.Line({7.3f, 7.8f}, {7.3f, 12.0f}, 1.1f);
			pen.Line({8.8f, 8.8f}, {8.8f, 11.2f}, 1.1f);
			pen.Line({10.3f, 9.4f}, {10.3f, 10.6f}, 1.1f);
			break;
		case Icon::MIDIFile:
			DrawSheet(pen);
			DrawNote(pen, 7.0f, 11.4f, 0.65f);
			break;
		case Icon::ProjectFile:
			DrawSheet(pen);
			pen.Rect(5.4f, 7.5f, 9.0f, 8.7f);
			pen.Rect(7.0f, 9.5f, 10.8f, 10.7f);
			pen.Rect(5.4f, 11.5f, 8.2f, 12.5f);
			break;
		case Icon::Plug:
			pen.Rect(5.0f, 1.5f, 6.5f, 5.0f);
			pen.Rect(9.5f, 1.5f, 11.0f, 5.0f);
			pen.Polygon({{3.5f, 5.0f}, {12.5f, 5.0f}, {12.5f, 7.5f}, {10.0f, 10.5f}, {6.0f, 10.5f}, {3.5f, 7.5f}});
			pen.Rect(7.25f, 10.0f, 8.75f, 14.5f);
			break;
		case Icon::Device:
			pen.Frame(1.5f, 3.5f, 14.5f, 12.5f, 1.2f);
			pen.Ring(5.5f, 8.0f, 1.9f, 1.2f);
			pen.Rect(9.0f, 6.0f, 12.5f, 7.1f);
			pen.Rect(9.0f, 8.9f, 12.5f, 10.0f);
			break;
		case Icon::Rack:
			for (const f32 top : {2.0f, 6.5f, 11.0f}) {
				pen.Frame(1.5f, top, 14.5f, top + 3.5f, 1.1f);
				pen.Rect(3.6f, top + 1.2f, 5.2f, top + 2.3f);
			}
			break;
		case Icon::Window:
			pen.Frame(2.0f, 3.0f, 14.0f, 13.0f, 1.2f);
			pen.Rect(2.0f, 3.0f, 14.0f, 6.0f);
			break;
		case Icon::Knob:
			pen.Arc(8.0f, 8.5f, 5.2f, 0.375f, 1.125f);
			pen.Line({8.0f, 8.5f}, {10.8f, 5.7f});
			break;
		case Icon::List:
			for (const f32 y : {4.0f, 8.0f, 12.0f}) {
				pen.Rect(2.5f, y - 0.75f, 4.0f, y + 0.75f);
				pen.Rect(5.5f, y - 0.75f, 13.5f, y + 0.75f);
			}
			break;
		case Icon::Target:
			pen.Ring(8.0f, 8.0f, 4.2f, 1.3f);
			pen.Disc(8.0f, 8.0f, 1.4f);
			pen.Rect(7.35f, 1.0f, 8.65f, 3.6f);
			pen.Rect(7.35f, 12.4f, 8.65f, 15.0f);
			pen.Rect(1.0f, 7.35f, 3.6f, 8.65f);
			pen.Rect(12.4f, 7.35f, 15.0f, 8.65f);
			break;
		case Icon::Clip:
			pen.Frame(1.5f, 4.0f, 14.5f, 12.0f, 1.2f);
			pen.Rect(1.5f, 4.0f, 14.5f, 6.5f);
			break;
		case Icon::Note:
			DrawNote(pen, 5.8f, 12.0f, 1.15f);
			break;
		case Icon::Link:
			pen.Ring(5.6f, 8.0f, 3.2f, 1.4f);
			pen.Ring(10.4f, 8.0f, 3.2f, 1.4f);
			break;
		case Icon::Warning:
			pen.Polygon({{8.0f, 1.8f}, {15.0f, 14.0f}, {1.0f, 14.0f}});
			pen.Cut({{7.25f, 6.0f}, {8.75f, 6.0f}, {8.75f, 10.0f}, {7.25f, 10.0f}});
			pen.Cut({{7.25f, 11.2f}, {8.75f, 11.2f}, {8.75f, 12.6f}, {7.25f, 12.6f}});
			break;
		case Icon::Power:
			pen.Arc(8.0f, 8.6f, 5.0f, -0.16f, 0.66f);
			pen.Line({8.0f, 2.2f}, {8.0f, 7.4f});
			break;
		case Icon::Check:
			pen.Path({{3.5f, 8.5f}, {6.7f, 11.7f}, {12.7f, 4.7f}}, 1.8f);
			break;
		case Icon::Expand:
			pen.Path({{3.0f, 7.0f}, {3.0f, 3.0f}, {7.0f, 3.0f}});
			pen.Line({3.0f, 3.0f}, {7.0f, 7.0f});
			pen.Path({{13.0f, 9.0f}, {13.0f, 13.0f}, {9.0f, 13.0f}});
			pen.Line({13.0f, 13.0f}, {9.0f, 9.0f});
			break;
		case Icon::Shrink:
			pen.Path({{2.5f, 7.0f}, {7.0f, 7.0f}, {7.0f, 2.5f}});
			pen.Line({7.0f, 7.0f}, {2.8f, 2.8f});
			pen.Path({{13.5f, 9.0f}, {9.0f, 9.0f}, {9.0f, 13.5f}});
			pen.Line({9.0f, 9.0f}, {13.2f, 13.2f});
			break;
		}
		return pen.Take();
	}
}
