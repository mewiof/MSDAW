#include "Cards/RackBody.h"

#include "Cards/CardRow.h"
#include "Devices/DeviceParams.h"
#include "Edit/DeviceEdits.h"

#include <algorithm>
#include <format>

namespace daw {
	RackBody::RackBody(Studio& studio, ElementHandle parent, const Device& device, u32 depth) : CardBody(studio, device.id), mDepth(depth) {
		const ElementHandle all = mKit.Box(parent, "rack-parts");
		const ElementHandle views = mKit.Box(all, "rack-views");
		const auto view = [&](Icon icon, const char* tooltip, const char* setting) {
			const IconButton::Look look = {.size = 13.0f, .classes = "tool-button"};
			return IconButton(mKit, views, icon, tooltip, [this, setting] { SetSetting(setting, GetSetting(setting, 1.0) > 0.5 ? 0.0 : 1.0); }, look);
		};
		mShowMacros = view(Icon::Knob, "Macros", "macros");
		mShowChains = view(Icon::List, "Chains", "chains");
		mShowDevices = view(Icon::Device, "Devices", "devices");

		MakeMacros(all);
		mChainsPart = mKit.Box(all, "rack-chains");
		mChains = std::make_unique<ChainList>(studio, mChainsPart, device.id, [this](ChainID chain) { OpenChain(chain); });
		mDevicesPart = mKit.Box(all, "rack-devices");
	}

	RackBody::~RackBody() = default;

	Card* RackBody::Find(DeviceID device) {
		return mDevices ? mDevices->Find(device) : nullptr;
	}

	void RackBody::OpenChain(ChainID id) {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), GetDevice());
		if (!place)
			return;
		const std::vector<Ref<Chain>>& chains = place.device->GetRack()->chains;
		const auto found = std::ranges::find(chains, id, [](const Ref<Chain>& chain) { return chain->id; });
		if (found != chains.end())
			SetSetting("chain", (f64)(found - chains.begin()));
	}

	void RackBody::Update(const Device& device) {
		const Rack& rack = *device.GetRack();
		const bool macros = GetSetting("macros", 1.0) > 0.5;
		const bool chains = GetSetting("chains", 1.0) > 0.5;
		const bool devices = GetSetting("devices", 1.0) > 0.5;
		mShowMacros.SetOn(macros);
		mShowChains.SetOn(chains);
		mShowDevices.SetOn(devices);
		mKit.SetShown(mMacros, macros);
		mKit.SetShown(mChainsPart, chains);
		mKit.SetShown(mDevicesPart, devices);

		const usize index = std::min((usize)std::max(GetSetting("chain", 0.0), 0.0), rack.chains.size() - 1);
		const Chain& open = *rack.chains[index];
		if (macros)
			UpdateMacros(device);
		if (chains)
			mChains->Update(rack, open.id);
		if (!devices) {
			mDevices.reset();
			return;
		}
		if (!mDevices || !(mDevices->GetOwner() == OwnerID(open.id)))
			mDevices = std::make_unique<CardRow>(mStudio, mDevicesPart, open.id, mDepth + 1);
		mDevices->Update(open.devices);
	}

	void RackBody::MakeMacros(ElementHandle parent) {
		mMacros = mKit.Box(parent, "rack-macros");
		const ElementHandle head = mKit.Box(mMacros, "card-tools");
		mMap = mKit.Button(head, "Map", [this] {
			Mapper& mapper = mSession.GetMapper();
			if (mapper.GetDevice() == GetDevice())
				mapper.Stop();
			else
				mapper.Start(GetDevice());
		}, "button small-button");
		GetContext().SetTooltip(mMap, "Click a control in the rack + a macro (any order).\nEsc to finish");
		const IconButton::Look small = {.size = 10.0f, .classes = "tool-button"};
		IconButton(mKit, head, Icon::Minus, "Remove a macro", [this] { SetMacroCount(-1); }, small);
		mCount = mKit.Label(head, "", "caption");
		IconButton(mKit, head, Icon::Plus, "Add a macro", [this] { SetMacroCount(1); }, small);
		mList = IconButton(mKit, head, Icon::List, "Mappings of the macros", [this] { mLinks.Open(mList.GetElement(), GetDevice()); }, {.size = 12.0f, .classes = "tool-button"});
		mOffered = mKit.Label(head, "", "caption fill");
		for (ElementHandle& row : mRows)
			row = mKit.Box(mMacros, "row");
	}

	void RackBody::SetMacroCount(i32 change) {
		mDocument.Apply("Macro Count", [&](Draft& draft) {
			Rack& rack = *draft.EditDevice(GetDevice())->GetRack();
			rack.macroCount = (u32)std::clamp((i32)rack.macroCount + change, 1, (i32)kMacroCount);
		});
	}

	void RackBody::MakeCells(u32 count) {
		if (mCells.size() == count)
			return;
		mCells.clear();
		for (const ElementHandle row : mRows)
			mKit.Clear(row);
		const u32 columns = (count + 1) / 2;
		for (u32 macro = 0; macro < count; ++macro) {
			Cell& cell = mCells.emplace_back();
			cell.box = mKit.Box(mRows[macro < columns ? 0 : 1], "macro-cell");
			cell.knob = std::make_unique<Knob>(mStudio, cell.box, std::make_unique<ParamSource>(mStudio, GetParam(rack::MacroParam(macro))));
			cell.knob->onMenu = [this, macro](std::vector<ui::Widgets::MenuItem>& items) { FillMacroMenu(macro, items); };
			cell.map = mKit.Button(cell.box, "Map", [this, macro] { mSession.GetMapper().PressMacro(macro); }, "button macro-map");
		}
	}

	void RackBody::UpdateMacros(const Device& device) {
		const Rack& rack = *device.GetRack();
		const Mapper& mapper = mSession.GetMapper();
		const bool mapping = mapper.GetDevice() == GetDevice();
		MakeCells(rack.macroCount);
		mKit.SetText(mCount, std::format("{}", rack.macroCount));
		mKit.SetClass(mMap, "button-on", mapping);
		std::string offered;
		if (mapping)
			offered = mapper.GetOffered().owner ? mSession.GetControls().GetName(mapper.GetOffered()) : mapper.GetArmed() < kMacroCount ? "Click controls" : "Click a control";
		mKit.SetText(mOffered, offered);
		for (u32 macro = 0; macro < rack.macroCount; ++macro) {
			Cell& cell = mCells[macro];
			cell.knob->SetLabel(rack.macros[macro].title);
			cell.knob->SetPaint(rack.macros[macro].color ? ToPaint(rack.macros[macro].color) : theme::kNoPaint);
			mKit.SetShown(cell.map, mapping);
			mKit.SetClass(cell.map, "button-on", mapping && (mapper.GetArmed() == macro || mapper.GetOffered().owner));
		}
		mLinks.Update();
	}

	void RackBody::RenameMacro(u32 macro) {
		if (macro >= mCells.size())
			return;
		const DevicePlace place = find::DeviceByID(mDocument.Get(), GetDevice());
		const ElementHandle knob = mCells[macro].knob->GetElement();
		mStudio.GetEntry().Open(knob, {0.0f, -2.0f, mKit.GetBox(knob).w, 18.0f}, place.device->GetRack()->macros[macro].title, mLife.Guard([this, macro](std::string_view typed) {
			mDocument.Apply("Rename Macro", [&](Draft& draft) { draft.EditDevice(GetDevice())->GetRack()->macros[macro].title = std::string(typed); });
		}));
	}

	void RackBody::FillMacroMenu(u32 macro, std::vector<ui::Widgets::MenuItem>& items) {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), GetDevice());
		const auto add = [&](std::string label, bool separated, std::function<void()> action) -> ui::Widgets::MenuItem& {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.separatorBefore = separated;
			item.onSelect = std::move(action);
			return items.emplace_back(std::move(item));
		};
		add("Rename Macro", true, [this, macro] { RenameMacro(macro); });
		add("Color...", false, [this, macro, anchor = GetContext().GetPointerPosition(), color = place.device->GetRack()->macros[macro].color] {
			mPalette.Open(anchor, color, true, mLife.Guard([this, macro](Color picked, const void* owner) {
				Change(owner, "Macro Color", [&](Draft& draft) { draft.EditDevice(GetDevice())->GetRack()->macros[macro].color = picked; });
			}));
		});
		add("Show Mappings", false, [this] { mLinks.Open(mList.GetElement(), GetDevice()); });
		add("Unmap All", false, [this, macro] {
			mDocument.Apply("Unmap Macro", [&](Draft& draft) { edits::UnmapMacro(draft, GetDevice(), macro); });
		}).enabled = std::ranges::any_of(place.device->GetRack()->mappings, [&](const Mapping& mapping) { return mapping.macro == macro; });
	}
}
