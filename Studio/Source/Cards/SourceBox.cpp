#include "Cards/SourceBox.h"

#include "Edit/DeviceEdits.h"

#include <format>

namespace daw {
	void SourceBox::Draw(Painter& painter) {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		const Sidechain* sidechain = place ? place.device->GetSidechain() : nullptr;
		if (!sidechain)
			return;
		const ui::Rect area = painter.GetArea();
		const Track* source = find::TrackByID(mDocument.Get(), sidechain->source);
		const bool lost = !source && !sidechain->sourceName.empty();
		painter.Fill(area, IsHovered() ? theme::kHover : theme::kRaised, theme::kRadius);
		painter.Frame(area, theme::kBorder, 1.0f, theme::kRadius);
		if (source)
			painter.Fill({1.0f, 1.0f, 3.0f, area.h - 2.0f}, ToPaint(source->color));
		const std::string text = source ? source->name : lost ? std::format("{} (deleted)", sidechain->sourceName) : "Choose source...";
		painter.Text({9.0f, 0.0f, area.w - 24.0f, area.h}, text, {.size = theme::kFontCaption, .paint = source ? theme::kText : lost ? theme::kDanger : theme::kTextMuted});
		painter.Icon(Icon::CaretDown, area.w - 9.0f, area.h / 2.0f, 10.0f, theme::kTextMuted);
		if (IsHovered())
			SetHint("Source track");
	}

	void SourceBox::OnRelease() {
		const Vec2 at = GetMouse();
		const Project& project = mDocument.Get();
		const DevicePlace place = find::DeviceByID(project, mDevice);
		if (at.x < 0.0f || at.y < 0.0f || at.x >= GetWidth() || at.y >= GetHeight() || !place || !place.device->GetSidechain())
			return;
		const TrackID current = place.device->GetSidechain()->source;
		std::vector<ui::Widgets::MenuItem> items;
		const auto add = [&](std::string label, TrackID track, bool enabled) {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.checked = track == current;
			item.enabled = enabled;
			item.onSelect = [this, track] { mDocument.Apply("Sidechain Source", [&](Draft& draft) { edits::SetSidechainSource(draft, mDevice, track); }); };
			items.push_back(std::move(item));
		};
		add("None", {}, true);
		find::ForEachTrack(project.tracks, [&](const Track& track, u32 depth) { add(std::string(depth * 3, ' ') + track.name, track.id, &track != place.track); });
		mStudio.OpenMenu(View::mLife, mKit.GetUnder(GetElement()), std::move(items));
	}
}
