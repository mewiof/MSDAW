#pragma once

#include "Cards/CardBody.h"
#include "Cards/ParamRows.h"
#include "Cards/SourceBox.h"
#include "Views/ParamPicker.h"

namespace daw {
	class PluginBody final : public CardBody {
	public:
		PluginBody(Studio& studio, ElementHandle parent, DeviceID device);
		~PluginBody() override;

		f32 GetWidth() const override { return 250.0f; }
		void Update(const Device& device) override;
	private:
		std::vector<ParamRef> GetShown(const Plugin& plugin, const PluginInstance& instance) const;
		void Choose();

		ElementHandle mTrouble;
		ElementHandle mText;
		ElementHandle mRetry;
		ElementHandle mControls;
		ElementHandle mTools;
		ElementHandle mLearn;
		ElementHandle mChoose;
		ElementHandle mAll;
		ElementHandle mClear;
		std::unique_ptr<SourceBox> mSource;
		std::unique_ptr<ParamRows> mRows;
		ParamPicker mPicker{mStudio};

		struct Listed {
			const PluginInstance* instance = nullptr;
			u64 plan = 0;
			bool all = false;
			bool learning = false;
			bool operator==(const Listed&) const = default;
		};
		Listed mListed;
	};
}
