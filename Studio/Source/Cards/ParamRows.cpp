#include "Cards/ParamRows.h"

#include <cmath>

namespace daw {
	void ParamRows::Show(std::vector<ParamRef> params, std::string hint) {
		mHint = std::move(hint);
		if (params != mParams)
			mParams = std::move(params);
	}

	void ParamRows::Update() {
		const f32 height = GetHeight();
		if (height <= 0.0f)
			return;
		const usize first = (usize)(GetScroll() / GetRowHeight());
		const usize shown = (usize)std::ceil(height / GetRowHeight()) + 1;
		while (mBoxes.size() < shown) {
			Box& made = mBoxes.emplace_back();
			made.box = std::make_unique<ValueBox>(mStudio, GetElement(), std::make_unique<ParamSource>(mStudio, ParamRef()));
			made.box->onMenu = [this, index = mBoxes.size() - 1](std::vector<ui::Widgets::MenuItem>& items) {
				if (onMenu)
					onMenu(mBoxes[index].param, items);
			};
		}
		for (usize row = first; row < first + mBoxes.size(); ++row) {
			Box& box = mBoxes[row % mBoxes.size()];
			const bool used = row < mParams.size() && row < first + shown;
			mKit.SetShown(box.box->GetElement(), used);
			if (!used)
				continue;
			if (!(box.param == mParams[row])) {
				box.param = mParams[row];
				box.box->SetSource(std::make_unique<ParamSource>(mStudio, box.param));
			}
			box.box->SetCaption(mSession.GetControls().GetName(box.param));
			mKit.Place(box.box->GetElement(), 0.0f, (f32)row * GetRowHeight() - GetScroll() + 1.0f, GetRowWidth(), GetRowHeight() - 2.0f);
		}
	}
}
