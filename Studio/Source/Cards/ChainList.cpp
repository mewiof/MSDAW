#include "Cards/ChainList.h"

#include "Edit/DeviceEdits.h"

#include <algorithm>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kRowHeight = 24.0f;
		constexpr f32 kMeter = 5.0f;
		constexpr f32 kControls = 142.0f;
	}

	ChainList::ChainList(Studio& studio, ElementHandle parent, DeviceID rack, std::function<void(ChainID)> onOpen) : View(studio), mRack(rack), mOnOpen(std::move(onOpen)) {
		mRows = mKit.Scroller(parent, "chain-rows");
		mKit.Button(parent, "+ Chain", [this] {
			const ChainID added = mDocument.Apply("Add Chain", [&](Draft& draft) {
				const DevicePlace place = find::DeviceByID(draft.Get(), mRack);
				return edits::AddChain(draft, mRack, std::format("Chain {}", place.device->GetRack()->chains.size() + 1));
			});
			mOnOpen(added);
		}, "button small-button");
	}

	void ChainList::Update(const Rack& rack, ChainID open) {
		std::vector<std::unique_ptr<Row>> rows;
		bool moved = false;
		for (const Ref<Chain>& chain : rack.chains) {
			const auto found = std::ranges::find_if(mList, [&](const std::unique_ptr<Row>& row) { return row && row->GetChain() == chain->id; });
			moved |= found == mList.end() || (usize)(found - mList.begin()) != rows.size();
			rows.push_back(found != mList.end() ? std::move(*found) : std::make_unique<Row>(*this, mRows, chain->id));
		}
		mList = std::move(rows);
		if (moved) {
			for (const std::unique_ptr<Row>& row : mList)
				GetContext().AppendChild(mRows, row->GetElement());
		}
		for (usize i = 0; i < mList.size(); ++i) {
			const Chain& chain = *rack.chains[i];
			mList[i]->Update(chain, chain.color ? chain.color : rack.color, chain.id == open);
		}
	}

	usize ChainList::FindGap(f32 y) const {
		usize gap = 0;
		for (const std::unique_ptr<Row>& row : mList) {
			const ui::Rect box = mKit.GetBox(row->GetElement());
			gap += y > box.y + box.h / 2.0f;
		}
		return gap;
	}

	void ChainList::Toggle(ChainID id, bool Mixer::* flag, std::string_view label) {
		mDocument.Apply(std::string(label), [&](Draft& draft) {
			if (Chain* chain = draft.EditChain(id))
				chain->mixer.*flag = !(chain->mixer.*flag);
		});
	}

	ChainList::Row::Row(ChainList& list, ElementHandle parent, ChainID chain) : Canvas(list.mKit, parent, "chain-row"), View(list.mStudio), mList(list), mChain(chain) {
		TakeDrops();
		mKit.Box(GetElement(), "fill");
		const auto look = [](Paint lit) { return IconButton::Look{.size = 12.0f, .classes = "tool-button", .lit = lit}; };
		mMute = IconButton(mKit, GetElement(), Icon::Speaker, "Mute", [this] { mList.Toggle(mChain, &Mixer::mute, "Mute Chain"); }, look(theme::kAccent));
		mSolo = IconButton(mKit, GetElement(), Icon::Headphones, "Solo", [this] { mList.Toggle(mChain, &Mixer::solo, "Solo Chain"); }, look(theme::kSolo));
		mVolume = std::make_unique<ValueBox>(mStudio, GetElement(), std::make_unique<ParamSource>(mStudio, ParamRef{chain, (ParamKey)MixerParam::Volume, {}}), "value-box chain-volume");
		mPan = std::make_unique<ValueBox>(mStudio, GetElement(), std::make_unique<ParamSource>(mStudio, ParamRef{chain, (ParamKey)MixerParam::Pan, {}}), "value-box chain-pan");
	}

	void ChainList::Row::Update(const Chain& chain, Color color, bool open) {
		mName = chain.name;
		mPaint = color ? ToPaint(color) : theme::kTextDim;
		mOpen = open;
		mMute.SetOn(chain.mixer.mute);
		mMute.SetIcon(chain.mixer.mute ? Icon::SpeakerOff : Icon::Speaker);
		mSolo.SetOn(chain.mixer.solo);
		mMeter.Update(mEngine.TakePeak(mChain), mStudio.GetSeconds());
	}

	void ChainList::Row::Draw(Painter& painter) {
		const ui::Rect area = painter.GetArea();
		painter.Fill(area, mOpen ? theme::kHover : IsHovered() ? theme::kRaised : theme::kPanel);
		painter.Fill({0.0f, 0.0f, 3.0f, area.h}, mPaint);
		painter.Text({8.0f, 0.0f, area.w - kControls - 10.0f, area.h}, mName, {.paint = theme::kText});
		mMeter.Draw(painter, {area.w - kMeter - 2.0f, 3.0f, kMeter, area.h - 6.0f});
		painter.Horizontal(area.h - 1.0f, 0.0f, area.w, theme::kBorder);
		DrawPress(painter, area);
		if (IsDropTarget())
			painter.Frame(area, theme::kAccent, 2.0f);
		if (mList.mGap) {
			const auto at = std::ranges::find(mList.mList, this, [](const std::unique_ptr<Row>& row) { return row.get(); });
			const usize index = (usize)(at - mList.mList.begin());
			if (*mList.mGap == index)
				painter.Fill({0.0f, 0.0f, area.w, 2.0f}, theme::kAccent);
			else if (*mList.mGap == index + 1 && index + 1 == mList.mList.size())
				painter.Fill({0.0f, area.h - 2.0f, area.w, 2.0f}, theme::kAccent);
		}
	}

	void ChainList::Row::OnPress(Vec2) {
		mWorkspace.area = Area::Devices;
		mList.mOnOpen(mChain);
	}

	void ChainList::Row::OnDrag(Vec2 at) {
		if (!mMoving && (at.y < -2.0f || at.y > kRowHeight + 2.0f))
			mMoving = true;
		if (mMoving)
			mList.mGap = mList.FindGap(mKit.GetBox(GetElement()).y + at.y);
	}

	void ChainList::Row::OnRelease() {
		const std::optional<usize> gap = std::exchange(mList.mGap, std::nullopt);
		if (std::exchange(mMoving, false) && gap)
			mDocument.Apply("Move Chain", [&](Draft& draft) { edits::MoveChain(draft, mChain, *gap); });
	}

	void ChainList::Row::Rename() {
		mStudio.GetEntry().Open(GetElement(), {4.0f, 1.0f, GetWidth() - kControls - 4.0f, kRowHeight - 3.0f}, mName, View::mLife.Guard([this](std::string_view typed) {
			mDocument.Apply("Rename Chain", [&](Draft& draft) {
				if (Chain* chain = draft.EditChain(mChain))
					chain->name = std::string(typed);
			});
		}));
	}

	void ChainList::Row::OnRightClick(Vec2) {
		std::vector<ui::Widgets::MenuItem> items;
		const auto add = [&](std::string label, bool separated, std::function<void()> action) -> ui::Widgets::MenuItem& {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.separatorBefore = separated;
			item.onSelect = std::move(action);
			return items.emplace_back(std::move(item));
		};
		add("Rename", false, [this] { Rename(); });
		add("Color...", false, [this, anchor = GetContext().GetPointerPosition()] {
			const ChainPlace place = find::ChainByID(mDocument.Get(), mChain);
			mList.mPalette.Open(anchor, place.chain->color, true, View::mLife.Guard([this](Color color, const void* owner) {
				Change(owner, "Chain Color", [&](Draft& draft) {
					if (Chain* chain = draft.EditChain(mChain))
						chain->color = color;
				});
			}));
		});
		add("Show Volume Automation", true, [this] { mStudio.ShowAutomation({mChain, (ParamKey)MixerParam::Volume, {}}); });
		add("Show Pan Automation", false, [this] { mStudio.ShowAutomation({mChain, (ParamKey)MixerParam::Pan, {}}); });
		add("Delete", true, [this] { mDocument.Apply("Delete Chain", [&](Draft& draft) { edits::RemoveChain(draft, mChain); }); }).enabled = mList.mList.size() > 1;
		mStudio.OpenMenu(View::mLife, std::move(items));
	}

	bool ChainList::Row::OnDragOver(Vec2) {
		return !mList.mDrops.DescribeDevice(mChain).empty();
	}

	void ChainList::Row::OnDrop(Vec2) {
		mList.mDrops.DropDevice(mChain, (usize)-1);
	}
}
