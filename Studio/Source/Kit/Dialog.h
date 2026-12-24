#pragma once

#include "Kit/Kit.h"

namespace daw {
	class Dialog {
	public:
		explicit Dialog(Kit& kit) : mKit(kit) {}
		~Dialog() { Close(); }
		Dialog(const Dialog&) = delete;
		Dialog& operator=(const Dialog&) = delete;

		ElementHandle Open(std::string_view title, f32 width, std::function<void()> onCancel = {});
		void AddText(std::string_view text);
		ElementHandle AddButton(std::string_view text, std::function<void()> onClick, bool chosen = false);
		ElementHandle AddSideButton(std::string_view text, std::function<void()> onClick);
		void Close();
		bool IsOpen() const { return mRoot.IsValid(); }
	private:
		Kit& mKit;
		ElementHandle mRoot;
		ElementHandle mBody;
		ElementHandle mSide;
		ElementHandle mButtons;
		std::function<void()> mOnCancel;
	};
}
