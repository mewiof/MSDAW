#include "Cards/PluginBody.h"

#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"

#include <format>

namespace daw {
	PluginBody::PluginBody(Studio& studio, ElementHandle parent, DeviceID device) : CardBody(studio, device) {
		mTrouble = mKit.Box(parent, "column fill");
		mText = mKit.Label(mTrouble, "", "card-text");
		mRetry = mKit.Button(mKit.Box(mTrouble, "row"), "Try Again", [this] { mSession.RetryPlugin(GetDevice()); }, "button small-button");

		mControls = mKit.Box(parent, "column fill");
		mTools = mKit.Box(mControls, "card-tools");
		const auto button = [&](const char* label, const char* tooltip, std::function<void()> onClick) {
			const ElementHandle made = mKit.Button(mTools, label, std::move(onClick), "button small-button");
			GetContext().SetTooltip(made, tooltip);
			return made;
		};
		mLearn = button("Learn", "Add knobs turned in the plugin's window to this card", [this] {
			PluginEdits& edits = mSession.GetPluginEdits();
			const bool on = edits.GetLearning() != GetDevice();
			edits.SetLearning(on ? GetDevice() : DeviceID());
			if (on)
				mStudio.OpenEditor(GetDevice());
		});
		mChoose = button("Choose", "Choose controls for this card", [this] { Choose(); });
		mAll = button("All", "Show all parameters", [this] { SetSetting("all", GetSetting("all", 0.0) > 0.5 ? 0.0 : 1.0); });
		mClear = button("Clear", "Remove all controls from this card", [this] { mDocument.Apply("Clear Card", [&](Draft& draft) { edits::SetPanel(draft, GetDevice(), {}); }); });
		mSource = std::make_unique<SourceBox>(studio, mControls, device, "value-box card-source");
		mRows = std::make_unique<ParamRows>(studio, mControls);
		mRows->onMenu = [this](const ParamRef& param, std::vector<ui::Widgets::MenuItem>& items) {
			const DevicePlace place = find::DeviceByID(mDocument.Get(), GetDevice());
			const std::vector<ParamKey>& panel = place.device->GetPlugin()->panel;
			const bool there = std::ranges::find(panel, param.key) != panel.end();
			ui::Widgets::MenuItem item;
			item.label = there ? "Remove from Card" : "Add to Card";
			item.separatorBefore = true;
			item.onSelect = [this, param, there] {
				mDocument.Apply(there ? "Remove Control from Card" : "Add Control to Card", [&](Draft& draft) {
					if (there)
						edits::RemovePanelControl(draft, GetDevice(), param.key);
					else
						edits::AddPanelControl(draft, GetDevice(), param.key);
				});
			};
			items.push_back(std::move(item));
		};
	}

	PluginBody::~PluginBody() {
		if (mSession.GetPluginEdits().GetLearning() == GetDevice())
			mSession.GetPluginEdits().SetLearning({});
	}

	std::vector<ParamRef> PluginBody::GetShown(const Plugin& plugin, const PluginInstance& instance) const {
		if (plugin.panel.empty())
			return !instance.HasEditor() || GetSetting("all", 0.0) > 0.5 ? mSession.GetControls().List(GetDevice()) : std::vector<ParamRef>();
		std::vector<ParamRef> params;
		for (const ParamKey key : plugin.panel) {
			if (const u32 index = instance.FindParam(key); index < instance.GetParamCount())
				params.push_back({GetDevice(), key, instance.GetParams()[index].name});
		}
		return params;
	}

	void PluginBody::Update(const Device& device) {
		const Plugin& plugin = *device.GetPlugin();
		const PluginHost::State state = mSession.GetPlugins().GetState(GetDevice());
		const PluginInstance* instance = mSession.GetPlugins().Find(GetDevice());
		mKit.SetShown(mTrouble, !instance);
		mKit.SetShown(mControls, instance != nullptr);
		if (!instance) {
			const bool waits = state == PluginHost::State::Waiting || state == PluginHost::State::None;
			std::string text = waits ? "Loading..." : mSession.GetPlugins().GetError(GetDevice());
			if (text.empty())
				text = "Couldn't load the plugin";
			mKit.SetText(mText, text);
			mKit.SetShown(mRetry, !waits);
			return;
		}

		const bool learning = mSession.GetPluginEdits().GetLearning() == GetDevice();
		const bool window = instance->HasEditor();
		mKit.SetClass(mLearn, "button-on", learning);
		const bool all = GetSetting("all", 0.0) > 0.5;
		mKit.SetClass(mAll, "button-on", all);
		mKit.SetShown(mLearn, window);
		mKit.SetShown(mAll, window && plugin.panel.empty());
		mKit.SetShown(mClear, !plugin.panel.empty());
		mKit.SetShown(mSource->GetElement(), instance->HasSidechain());
		// can be thousands of parameters. A change of them makes a new plan
		if (const Listed now = {instance, mEngine.GetRuntime().GetSerial(), all, learning}; now != mListed) {
			mListed = now;
			mRows->Show(GetShown(plugin, *instance), learning ? "Turn a knob in the plugin's window" : "Use Learn/Choose to add controls");
		}
		mRows->Update();
	}

	void PluginBody::Choose() {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), GetDevice());
		if (!place)
			return;
		const auto isThere = [this](const ParamRef& param) {
			const DevicePlace now = find::DeviceByID(mDocument.Get(), GetDevice());
			return now && std::ranges::find(now.device->GetPlugin()->panel, param.key) != now.device->GetPlugin()->panel.end();
		};
		ParamPicker::Options options;
		options.marked = isThere;
		options.stays = true;
		mPicker.Open(mChoose, {{GetDeviceTitle(*place.device), mSession.GetControls().List(GetDevice())}}, [this, isThere](const ParamRef& param) {
			const bool there = isThere(param);
			mDocument.Apply(there ? "Remove Control from Card" : "Add Control to Card", [&](Draft& draft) {
				if (there)
					edits::RemovePanelControl(draft, GetDevice(), param.key);
				else
					edits::AddPanelControl(draft, GetDevice(), param.key);
			});
		}, std::move(options));
	}
}
