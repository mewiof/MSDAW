#include "Cards/LinkList.h"

#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"

#include <algorithm>
#include <format>

namespace daw {
	std::vector<LinkList::Link> LinkList::GetLinks() const {
		std::vector<Link> links;
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		if (place && place.device->GetRack()) {
			for (const Mapping& mapping : place.device->GetRack()->mappings)
				links.push_back({mapping.target, mapping.minimum, mapping.maximum, mapping.macro});
			std::ranges::stable_sort(links, {}, &Link::macro);
		} else if (place && place.device->GetModulator()) {
			for (const ModulatorTarget& target : place.device->GetModulator()->targets)
				links.push_back({target.param, target.minimum, target.maximum, 0, target.enabled});
		}
		return links;
	}

	void LinkList::Open(ElementHandle anchor, DeviceID device) {
		Close();
		mDevice = device;
		ui::Context& context = GetContext();
		mRoot = mKit.Popup("links");
		mRows = mKit.Scroller(mRoot, "links-rows");
		Fill();
		context.Events(mRoot).onPopupClosed = [this] { Close(); };
		const ui::Rect& box = context.GetLayout(anchor).borderBox;
		context.OpenPopup(mRoot, Vec2(box.x, box.y + box.h), ui::PopupFlags::None, box);
	}

	void LinkList::Close() {
		if (!mRoot.IsValid())
			return;
		ElementHandle root = std::exchange(mRoot, {});
		mBoxes.clear();
		if (!mKit.IsLive())
			return;
		if (GetContext().IsPopupOpen(root))
			GetContext().ClosePopup(root);
		mKit.Remove(root);
	}

	void LinkList::Update() {
		if (!mRoot.IsValid() || mProject == mDocument.GetRef() || mDocument.GetDragOwner())
			return;
		Fill();
	}

	void LinkList::SetRange(const ParamRef& target, bool maximum, f64 value, const Gesture& gesture) {
		const std::vector<Link> links = GetLinks();
		const auto link = std::ranges::find(links, target, &Link::target);
		if (link == links.end())
			return;
		const f64 low = maximum ? link->minimum : value;
		const f64 high = maximum ? value : link->maximum;
		Change(gesture, "Range", [&](Draft& draft) {
			if (Device* device = draft.EditDevice(mDevice); device && device->GetModulator()) {
				for (ModulatorTarget& entry : device->GetModulator()->targets) {
					if (entry.param == target) {
						entry.minimum = low;
						entry.maximum = high;
					}
				}
			} else {
				edits::SetMappingRange(draft, mDevice, target, low, high);
			}
		});
	}

	std::unique_ptr<ValueBox> LinkList::AddRange(ElementHandle row, const ParamRef& target, bool maximum) {
		ParamSpec spec = mSession.GetControls().GetSpec(target).value_or(ParamSpec());
		spec.label = maximum ? "Highest" : "Lowest";
		spec.initial = maximum ? spec.maximum : spec.minimum;
		class Range final : public NumberSource {
		public:
			Range(Studio& studio, ParamRef param, ParamSpec range, std::function<f64()> get, Setter set) : NumberSource(std::move(range), std::move(get), std::move(set)), mStudio(studio), mParam(std::move(param)) {}
			std::string Format(f64 value) const override { return mStudio.GetSession().GetControls().Format(mParam, value); }
			std::optional<f64> Parse(const std::string& text) const override { return mStudio.GetSession().GetControls().Parse(mParam, text); }
		private:
			Studio& mStudio;
			ParamRef mParam;
		};
		const auto get = [this, target, maximum] {
			const std::vector<Link> links = GetLinks();
			const auto link = std::ranges::find(links, target, &Link::target);
			return link == links.end() ? 0.0 : maximum ? link->maximum : link->minimum;
		};
		const auto set = [this, target, maximum](f64 value, const Gesture& gesture) { SetRange(target, maximum, value, gesture); };
		return std::make_unique<ValueBox>(mStudio, row, std::make_unique<Range>(mStudio, target, std::move(spec), get, set), "value-box links-range");
	}

	void LinkList::Fill() {
		mProject = mDocument.GetRef();
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		if (!place) {
			mStudio.Later(mLife, [this] { Close(); });
			return;
		}
		const std::vector<Link> links = GetLinks();
		mBoxes.clear();
		mKit.Clear(mRows);
		const Rack* rack = place.device->GetRack();
		if (links.empty()) {
			mKit.Label(mRows, rack ? "Nothing mapped yet. Turn on Map, click a control in the rack + a macro." : "No targets yet. Turn on Map, click a control.", "links-hint");
			return;
		}
		u32 shown = kMacroCount;
		for (const Link& link : links) {
			if (rack && link.macro != shown) {
				shown = link.macro;
				const Macro& macro = rack->macros[shown];
				const ElementHandle title = mKit.Label(mRows, macro.title.empty() ? std::format("Macro {}", shown + 1) : macro.title, "links-title");
				if (macro.color)
					GetContext().SetTint(title, ToPaint(macro.color));
			}
			const ElementHandle row = mKit.Box(mRows, "links-row");
			if (!rack) {
				const IconButton::Look look = {.size = 12.0f, .classes = "tool-button"};
				IconButton(mKit, row, Icon::Power, link.enabled ? "Turn target off (range unchanged)" : "Turn target on", [this, target = link.target, on = !link.enabled] {
					mDocument.Apply(on ? "Turn Target On" : "Turn Target Off", [&](Draft& draft) {
						for (ModulatorTarget& entry : draft.EditDevice(mDevice)->GetModulator()->targets) {
							if (entry.param == target)
								entry.enabled = on;
						}
					});
				}, look).SetOn(link.enabled);
			}
			mKit.Label(row, mSession.GetControls().Describe(link.target), "label fill");
			mBoxes.push_back(AddRange(row, link.target, false));
			mBoxes.push_back(AddRange(row, link.target, true));
			const IconButton::Look look = {.size = 10.0f, .classes = "tool-button"};
			IconButton(mKit, row, Icon::Close, "Remove target", [this, target = link.target] {
				mStudio.Later(mLife, [this, target] {
					mDocument.Apply("Unmap", [&](Draft& draft) {
						edits::Unmap(draft, mDevice, target);
						edits::RemoveTarget(draft, mDevice, target);
					});
				});
			}, look);
		}
	}
}
