#include "Cards/Card.h"

#include "Devices/DeviceTypes.h"
#include "Edit/DeviceEdits.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace daw {
	namespace {
		constexpr f32 kFoldedWidth = 26.0f;
		constexpr f32 kLamp = 12.0f;
		constexpr f32 kLeast = 180.0f;
	}

	Card::Card(Studio& studio, ElementHandle parent, const Device& device, u32 depth) : View(studio), mDevice(device.id), mRoot(mKit.Box(parent, "card")) {
		mTitle = std::make_unique<Title>(*this);
		if (device.GetPlugin()) {
			mKit.Box(mTitle->GetElement(), "fill");
			mWindow = IconButton(mKit, mTitle->GetElement(), Icon::Window, "Plugin window", [this] { ToggleWindow(); }, {.size = 12.0f, .classes = "tool-button"});
		}
		mSideName = mKit.Label(mRoot, "", "card-side name");
		mInner = mKit.Box(mRoot, "card-body");
		mBody = MakeCardBody(studio, mInner, device, depth);
		mWidth = mBody->GetWidth();
		if (mWidth > 0.0f) {
			mEdge = mKit.Box(mRoot, "card-edge");
			ui::ElementEvents& events = GetContext().Events(mEdge);
			events.onMouseDown = [this] {
				mFromX = GetContext().GetPointerPosition().x;
				mFromWidth = mKit.GetBox(mRoot).w;
			};
			events.onPressDrag = [this](Vec2 at) { mDocument.view.devices[mDevice].Set("width", std::clamp(mFromWidth + (at.x - mFromX) / mKit.GetScale(), kLeast, 1600.0f)); };
			events.onDoubleClick = [this] { mDocument.view.devices[mDevice].Set("width", 0.0); };
		}
	}

	Card::~Card() {
		mBody.reset();
		mTitle.reset();
		if (mKit.IsLive())
			mKit.Remove(mRoot);
	}

	Card* Card::Find(DeviceID device) {
		return device == mDevice ? this : mBody->Find(device);
	}

	bool Card::IsFolded() const {
		const auto found = mDocument.view.devices.find(mDevice);
		return found != mDocument.view.devices.end() && found->second.Get("folded", 0.0) > 0.5;
	}

	void Card::Update(const Device& device) {
		mName = GetDeviceTitle(device);
		mEnabled = device.enabled;
		mSelected = mWorkspace.devices.Contains(mDevice);
		mFolded = IsFolded();
		const Color color = device.GetRack() ? device.GetRack()->color : Color();
		mColor = color ? ToPaint(color) : theme::kNoPaint;

		mKit.SetClass(mRoot, "card-on", mSelected);
		mKit.SetClass(mTitle->GetElement(), "card-title-folded", mFolded);
		mKit.SetShown(mInner, !mFolded);
		mKit.SetShown(mSideName, mFolded);
		mKit.SetText(mSideName, mName);
		mKit.Restyle(mRoot, [&](ui::Style& style) {
			const auto view = mDocument.view.devices.find(mDevice);
			const f32 chosen = view != mDocument.view.devices.end() ? (f32)view->second.Get("width", 0.0) : 0.0f;
			style.width = mFolded ? ui::Length::Pixel(kFoldedWidth) : mWidth <= 0.0f ? ui::Length::Auto() : ui::Length::Pixel(chosen >= kLeast ? chosen : mWidth);
		});
		if (mEdge.IsValid())
			mKit.SetShown(mEdge, !mFolded);
		if (device.GetPlugin()) {
			const PluginInstance* plugin = mSession.GetPlugins().Find(mDevice);
			mKit.SetShown(mWindow.GetElement(), plugin && plugin->HasEditor() && !mFolded);
			mWindow.SetOn(plugin && plugin->IsEditorOpen());
		}
		if (!mFolded)
			mBody->Update(device);
	}

	std::string Card::Describe(const Device& device) const {
		std::string text = mName;
		const PluginInstance* instance = mSession.GetPlugins().Find(mDevice);
		if (const Plugin* plugin = device.GetPlugin())
			text += std::format("\n{}, {}", plugin->ref.format == PluginFormat::VST2 ? "VST2" : "VST3", plugin->ref.path);
		else if (const DeviceType* type = FindDeviceType(device.type))
			text += std::format("\n{}", type->description);
		const DeviceRuntime* runtime = mEngine.GetRuntime().FindDevice(mDevice);
		const u32 latency = instance ? instance->GetLatency(device) : runtime && runtime->processor ? runtime->processor->GetLatency(device) : 0;
		if (latency > 0)
			text += std::format("\nLatency: {} samples, {:.1f} ms (other tracks delayed to match)", latency, latency * 1000.0 / mEngine.GetSampleRate());
		return text;
	}

	std::vector<DeviceID> Card::GetTargets() const {
		return mWorkspace.devices.Contains(mDevice) ? mWorkspace.devices.Get() : std::vector<DeviceID>{mDevice};
	}

	void Card::Select(KeyMod mods) {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		if (!place)
			return;
		mWorkspace.area = Area::Devices;
		if (HasFlag(mods, KeyMod::Ctrl)) {
			mWorkspace.devices.Toggle(mDevice);
			return;
		}
		const DevicePlace focus = find::DeviceByID(mDocument.Get(), mWorkspace.devices.GetFocus());
		if (HasFlag(mods, KeyMod::Shift) && focus && focus.track == place.track && focus.chain == place.chain) {
			const std::vector<Ref<Device>>& row = place.chain ? place.chain->devices : place.track->devices;
			std::vector<DeviceID> range;
			for (usize i = std::min(focus.index, place.index); i <= std::max(focus.index, place.index); ++i)
				range.push_back(row[i]->id);
			mWorkspace.devices.Set(std::move(range), focus.device->id);
			return;
		}
		mWorkspace.SelectDevice(place.track->id, mDevice);
	}

	void Card::ToggleWindow() {
		const PluginInstance* plugin = mSession.GetPlugins().Find(mDevice);
		if (plugin && plugin->IsEditorOpen())
			mSession.CloseEditor(mDevice);
		else
			mStudio.OpenEditor(mDevice);
	}

	void Card::Rename() {
		const f32 width = std::max(mTitle->GetWidth() - 46.0f, 60.0f);
		mStudio.GetEntry().Open(mTitle->GetElement(), {20.0f, 1.0f, width, theme::kCardTitleHeight - 2.0f}, mName, mLife.Guard([this](std::string_view typed) {
			mDocument.Apply("Rename Device", [&](Draft& draft) { edits::SetDeviceName(draft, mDevice, std::string(typed)); });
		}));
	}

	void Card::OpenMenu() {
		const DevicePlace place = find::DeviceByID(mDocument.Get(), mDevice);
		if (!place)
			return;
		std::vector<ui::Widgets::MenuItem> items;
		for (const Command command : {Command::Cut, Command::Copy, Command::Paste, Command::Duplicate, Command::Delete})
			items.push_back(mStudio.MakeItem(command));
		items.push_back(mStudio.MakeItem(Command::ToggleActive, true));
		items.back().label = place.device->enabled ? "Turn Off" : "Turn On";
		items.push_back(mStudio.MakeItem(Command::Rename));
		items.push_back(mStudio.MakeItem(Command::Group, true));
		if (place.device->GetRack())
			items.push_back(mStudio.MakeItem(Command::Ungroup));
		const auto add = [&](auto& list, std::string label, bool separated, std::function<void()> action) -> ui::Widgets::MenuItem& {
			ui::Widgets::MenuItem item;
			item.label = std::move(label);
			item.separatorBefore = separated;
			item.onSelect = std::move(action);
			return list.emplace_back(std::move(item));
		};
		add(items, mFolded ? "Unfold" : "Fold", true, [this] { SetFolded(!IsFolded()); });

		if (const Plugin* plugin = place.device->GetPlugin()) {
			const PluginInstance* instance = mSession.GetPlugins().Find(mDevice);
			if (instance && instance->HasNoteOutput()) {
				add(items, "Send Notes to Next Devices", true, [this, on = !plugin->makesNotes] {
					mDocument.Apply(on ? "Use Notes" : "Ignore Notes", [&](Draft& draft) { draft.EditDevice(mDevice)->GetPlugin()->makesNotes = on; });
				}).checked = plugin->makesNotes;
			}
			if (instance && instance->HasEditor() && EditorWindow::kScales) {
				ui::Widgets::MenuItem scaling;
				scaling.label = "Window Size";
				const auto choice = [&](std::string label, EditorScaling mode) {
					add(scaling.children, std::move(label), false, [this, mode] {
						mDocument.Apply("Window Size", [&](Draft& draft) { draft.EditDevice(mDevice)->GetPlugin()->scaling = mode; });
						const PluginInstance* running = mSession.GetPlugins().Find(mDevice);
						if (running && running->IsEditorOpen()) {
							mSession.CloseEditor(mDevice);
							mStudio.OpenEditor(mDevice);
						}
					}).checked = plugin->scaling == mode;
				};
				choice(std::format("Default ({})", mPreferences.nativeEditors ? "Sharp" : "Scaled"), EditorScaling::Default);
				choice("Sharp (Native)", EditorScaling::Native);
				choice("Scaled (System)", EditorScaling::Scaled);
				items.push_back(std::move(scaling));
			}
		}
		mStudio.OpenMenu(mLife, std::move(items));
	}

	void Card::Title::Draw(Painter& painter) {
		const ui::Rect area = painter.GetArea();
		Paint ground = mCard.mSelected ? theme::kDeviceTitleSelected : theme::kDeviceTitle;
		if (mCard.mColor.a > 0.0f)
			ground = Mix(ground, mCard.mColor, 0.4f);
		painter.Fill(area, mCard.mEnabled ? ground : theme::kChrome);
		if (mHeld)
			DrawPress(painter, area);
		if (!mCard.mFolded)
			painter.Horizontal(area.h - 1.0f, 0.0f, area.w, theme::kBorder);

		const f32 middle = theme::kCardTitleHeight / 2.0f - 0.5f;
		const Vec2 mouse = GetMouse();
		const bool over = IsHovered() && mouse.x < kLamp + 9.0f && mouse.y < theme::kCardTitleHeight;
		if (mCard.mEnabled)
			painter.Disc(kLamp, middle, 4.5f, over ? theme::kAccentHover : theme::kAccent);
		else
			painter.Ring(kLamp, middle, 4.0f, 1.5f, over ? theme::kTextMuted : theme::kTextDim);
		if (!mCard.mFolded)
			painter.Text({24.0f, 0.0f, area.w - 24.0f - (mCard.mWindow.GetElement().IsValid() ? 26.0f : 6.0f), area.h - 1.0f}, mCard.mName, {.paint = mCard.mEnabled ? theme::kText : theme::kTextDim, .weight = 600});
		if (IsHovered()) {
			const DevicePlace place = find::DeviceByID(mCard.mDocument.Get(), mCard.mDevice);
			SetHint(over ? (mCard.mEnabled ? "Turn off" : "Turn on") : place ? mCard.Describe(*place.device) : std::string());
		}
	}

	void Card::Title::OnPress(Vec2 at) {
		mFrom = at;
		mHeld = false;
		mCollapse = false;
		if (at.x < kLamp + 9.0f && at.y < theme::kCardTitleHeight) {
			mCard.mWorkspace.area = Area::Devices;
			mCard.mDocument.Apply(mCard.mEnabled ? "Turn Device Off" : "Turn Device On", [&](Draft& draft) { edits::SetDevicesEnabled(draft, mCard.GetTargets(), !mCard.mEnabled); });
			return;
		}
		mHeld = true;
		mCollapse = !HasAnyFlag(GetMods(), KeyMod::Ctrl | KeyMod::Shift) && mCard.mWorkspace.devices.Contains(mCard.mDevice) && mCard.mWorkspace.devices.GetCount() > 1;
		if (!mCollapse)
			mCard.Select(GetMods());
	}

	void Card::Title::OnDrag(Vec2 at) {
		constexpr f32 kThreshold = 5.0f;
		if (!mHeld || std::hypot(at.x - mFrom.x, at.y - mFrom.y) < kThreshold)
			return;
		mHeld = false;
		const std::vector<DeviceID> devices = mCard.GetTargets();
		const std::string text = devices.size() > 1 ? std::format("{} devices", devices.size()) : mCard.mName;
		mCard.mStudio.StartDrag({.devices = devices}, text);
	}

	void Card::Title::OnRelease() {
		if (std::exchange(mHeld, false) && mCollapse)
			mCard.Select(KeyMod::None);
	}

	void Card::Title::OnDoubleClick(Vec2 at) {
		if (at.x < kLamp + 9.0f && at.y < theme::kCardTitleHeight)
			return;
		if (mCard.mFolded)
			mCard.SetFolded(false);
		else if (mCard.mWindow.GetElement().IsValid() && mCard.mSession.GetPlugins().Find(mCard.mDevice))
			mCard.ToggleWindow();
		else
			mCard.Rename();
	}

	void Card::Title::OnRightClick(Vec2) {
		if (!mCard.mWorkspace.devices.Contains(mCard.mDevice))
			mCard.Select(KeyMod::None);
		else
			mCard.mWorkspace.devices.Focus(mCard.mDevice);
		mCard.mWorkspace.area = Area::Devices;
		mCard.OpenMenu();
	}
}
