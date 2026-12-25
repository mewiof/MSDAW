#pragma once

#include "Kit/Kit.h"

namespace daw {
	class FloatingWindow {
	public:
		FloatingWindow(Kit& kit, ElementHandle root, std::string_view title, Vec2 size);

		ElementHandle GetBody() const { return mBody; }
		bool IsOpen() const { return mOpen; }
		void SetOpen(bool open);
		void Update();
	private:
		bool IsUnderMouse() const;

		Kit& mKit;
		ElementHandle mRoot;
		ElementHandle mElement;
		ElementHandle mBody;
		IconButton mClose;
		Vec2 mSize;
		Vec2 mAt;
		Vec2 mGrab;
		bool mOpen = false;
		bool mPlaced = false;
	};
}
