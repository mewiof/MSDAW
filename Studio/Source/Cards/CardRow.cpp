#include "Cards/CardRow.h"

#include <algorithm>

namespace daw {
	void CardRow::Update(const std::vector<Ref<Device>>& devices) {
		std::vector<std::unique_ptr<Card>> cards;
		bool moved = devices.size() != mCards.size();
		for (const Ref<Device>& device : devices) {
			const auto found = std::ranges::find_if(mCards, [&](const std::unique_ptr<Card>& card) { return card && card->GetDevice() == device->id; });
			moved |= found == mCards.end() || (usize)(found - mCards.begin()) != cards.size();
			cards.push_back(found != mCards.end() ? std::move(*found) : std::make_unique<Card>(mStudio, GetElement(), *device, mDepth));
		}
		mCards = std::move(cards);
		if (moved) {
			for (const std::unique_ptr<Card>& card : mCards)
				GetContext().AppendChild(GetElement(), card->GetElement());
		}
		for (usize i = 0; i < mCards.size(); ++i)
			mCards[i]->Update(*devices[i]);
	}

	Card* CardRow::Find(DeviceID device) {
		for (const std::unique_ptr<Card>& card : mCards) {
			if (Card* found = card->Find(device))
				return found;
		}
		return nullptr;
	}

	usize CardRow::FindGap(f32 x) const {
		const f32 left = mKit.GetBox(GetElement()).x;
		usize gap = 0;
		for (const std::unique_ptr<Card>& card : mCards) {
			const ui::Rect box = mKit.GetBox(card->GetElement());
			gap += x > box.x - left + box.w / 2.0f;
		}
		return gap;
	}

	void CardRow::Draw(Painter& painter) {
		DrawPress(painter, painter.GetArea(), theme::kGhostHover);
		if (mCards.empty())
			painter.Text({14.0f, 0.0f, painter.GetWidth() - 20.0f, painter.GetHeight()}, mDepth == 0 ? "Drag instruments/effects here from the library" : "Drop devices here", {.paint = theme::kTextDim});
		if (!IsDropTarget())
			return;
		const usize gap = FindGap(GetMouse().x);
		const f32 left = mKit.GetBox(GetElement()).x;
		f32 x = 4.0f;
		if (gap < mCards.size()) {
			x = mKit.GetBox(mCards[gap]->GetElement()).x - left - 4.0f;
		} else if (!mCards.empty()) {
			const ui::Rect box = mKit.GetBox(mCards.back()->GetElement());
			x = box.x + box.w - left + 4.0f;
		}
		painter.Fill({x - 1.0f, 0.0f, 2.0f, painter.GetHeight()}, theme::kAccent);
	}

	void CardRow::OnPress(Vec2) {
		mWorkspace.area = Area::Devices;
		mWorkspace.devices.Clear();
	}

	void CardRow::OnRightClick(Vec2) {
		mWorkspace.area = Area::Devices;
		mWorkspace.devices.Clear();
		mStudio.OpenMenu(View::mLife, {mStudio.MakeItem(Command::Paste), mStudio.MakeItem(Command::SelectAll)});
	}

	bool CardRow::OnDragOver(Vec2) {
		return !mDrops.DescribeDevice(mOwner).empty();
	}

	void CardRow::OnDrop(Vec2 at) {
		mDrops.DropDevice(mOwner, FindGap(at.x));
	}
}
