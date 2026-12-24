#pragma once

#include "App/View.h"
#include "Kit/ListView.h"
#include "Views/ValueControl.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace daw {
	class ParamRows final : public ListView, View {
	public:
		ParamRows(Studio& studio, ElementHandle parent) : ListView(studio.GetKit(), parent), View(studio) {}

		void Show(std::vector<ParamRef> params, std::string hint);
		void Update();

		std::function<void(const ParamRef&, std::vector<ui::Widgets::MenuItem>&)> onMenu;
	protected:
		usize GetRowCount() const override { return mParams.size(); }
		void DrawRow(Painter&, usize, const ui::Rect&, bool) override {}
		std::string GetHint() const override { return mHint; }
	private:
		struct Box {
			std::unique_ptr<ValueBox> box;
			ParamRef param;
		};
		std::vector<Box> mBoxes;
		std::vector<ParamRef> mParams;
		std::string mHint;
	};
}
