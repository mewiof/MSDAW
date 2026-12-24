#pragma once

#include "Cards/Card.h"
#include "Views/TrackDrop.h"

#include <memory>
#include <vector>

namespace daw {
	class CardRow final : public Canvas, View {
	public:
		CardRow(Studio& studio, ElementHandle parent, OwnerID owner, u32 depth) : Canvas(studio.GetKit(), parent, "card-row"), View(studio), mOwner(owner), mDepth(depth) { TakeDrops(); }

		OwnerID GetOwner() const { return mOwner; }
		void Update(const std::vector<Ref<Device>>& devices);
		Card* Find(DeviceID device);
	protected:
		void Draw(Painter& painter) override;
		void OnPress(Vec2 at) override;
		void OnRightClick(Vec2 at) override;
		bool OnDragOver(Vec2 at) override;
		void OnDrop(Vec2 at) override;
	private:
		usize FindGap(f32 x) const;

		OwnerID mOwner;
		u32 mDepth;
		std::vector<std::unique_ptr<Card>> mCards;
		TrackDrop mDrops{mStudio};
	};
}
