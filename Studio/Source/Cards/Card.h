#pragma once

#include "Cards/CardBody.h"
#include "Kit/Canvas.h"

#include <memory>
#include <string>

namespace daw {
	class Card final : View {
	public:
		Card(Studio& studio, ElementHandle parent, const Device& device, u32 depth);
		~Card();

		DeviceID GetDevice() const { return mDevice; }
		ElementHandle GetElement() const { return mRoot; }
		Card* Find(DeviceID device);
		void Update(const Device& device);
		void Rename();
	private:
		class Title final : public Canvas {
		public:
			explicit Title(Card& card) : Canvas(card.mKit, card.mRoot, "card-title"), mCard(card) {}
		protected:
			void Draw(Painter& painter) override;
			void OnPress(Vec2 at) override;
			void OnDrag(Vec2 at) override;
			void OnRelease() override;
			void OnDoubleClick(Vec2 at) override;
			void OnRightClick(Vec2 at) override;
		private:
			Card& mCard;
			Vec2 mFrom;
			bool mHeld = false;
			bool mCollapse = false;
		};
		void Select(KeyMod mods);
		void OpenMenu();
		void ToggleWindow();
		bool IsFolded() const;
		void SetFolded(bool folded) { mDocument.view.devices[mDevice].Set("folded", folded ? 1.0 : 0.0); }
		std::string Describe(const Device& device) const;
		std::vector<DeviceID> GetTargets() const;

		DeviceID mDevice;
		f32 mWidth = 0.0f;
		ElementHandle mRoot;
		std::unique_ptr<Title> mTitle;
		IconButton mWindow;
		ElementHandle mSideName;
		ElementHandle mInner;
		std::unique_ptr<CardBody> mBody;
		ElementHandle mEdge;
		f32 mFromWidth = 0.0f;
		f32 mFromX = 0.0f;

		std::string mName;
		Paint mColor = theme::kNoPaint;
		bool mEnabled = true;
		bool mSelected = false;
		bool mFolded = false;
	};
}
