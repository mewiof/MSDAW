#include "Views/ParamPicker.h"

#include "Base/Text.h"
#include "Devices/DeviceTypes.h"

#include <algorithm>

namespace daw {
	std::vector<ParamPicker::Section> ParamPicker::MakeSections(TrackID id) const {
		const Project& project = mDocument.Get();
		const Track* track = find::TrackByID(project, id);
		if (!track)
			return {};
		std::vector<Section> sections;
		sections.push_back({"Automated", {}});
		sections.push_back({track->name, mSession.GetControls().List(id)});
		const auto addCurves = [&](OwnerID owner, const std::vector<Ref<Curve>>& curves) {
			for (const Ref<Curve>& curve : curves)
				sections.front().params.push_back({owner, curve->key, curve->name});
		};
		addCurves(id, track->curves);
		find::ForEachDevice(track->devices, [&](const Device& device) {
			addCurves(device.id, device.curves);
			sections.push_back({GetDeviceTitle(device), mSession.GetControls().List(device.id)});
			if (!device.GetRack())
				return;
			for (const Ref<Chain>& chain : device.GetRack()->chains) {
				addCurves(chain->id, chain->curves);
				sections.push_back({chain->name, mSession.GetControls().List(chain->id)});
			}
		});
		std::erase_if(sections, [](const Section& section) { return section.params.empty(); });
		return sections;
	}

	void ParamPicker::Open(ElementHandle anchor, std::vector<Section> sections, std::function<void(const ParamRef&)> onPick, Options options) {
		Close();
		mOnPick = std::move(onPick);
		mOptions = std::move(options);
		mEntries.clear();
		for (const Section& section : sections) {
			mEntries.push_back({{}, section.title, Lower(section.title)});
			for (const ParamRef& param : section.params) {
				const std::string name = section.title == "Automated" ? mSession.GetControls().Describe(param) : mSession.GetControls().GetName(param);
				mEntries.push_back({param, name, Lower(name)});
			}
		}

		ui::Context& context = GetContext();
		mRoot = mKit.Popup("picker");
		mSearch = std::make_unique<SearchField>(mKit, mRoot, "Search", [this](std::string_view text) { Search(text); }, [this](Key key) {
			if (key == Key::Up || key == Key::Down)
				mList->Move(key == Key::Up ? -1 : 1);
			else if (key == Key::Enter)
				Pick(mList->GetFocus());
			else if (key == Key::Escape)
				mStudio.Later(mLife, [this] { Close(); });
			else
				return false;
			return true;
		});
		mList = std::make_unique<List>(*this, mRoot);
		Search({});
		context.Events(mRoot).onPopupClosed = [this] { Close(); };
		const ui::Rect& box = context.GetLayout(anchor).borderBox;
		context.OpenPopup(mRoot, Vec2(box.x, box.y + box.h), ui::PopupFlags::None, box);
		mSearch->Focus();
	}

	void ParamPicker::Close() {
		if (!mRoot.IsValid())
			return;
		ElementHandle root = std::exchange(mRoot, {});
		mList.reset();
		mSearch.reset();
		if (!mKit.IsLive())
			return;
		if (GetContext().IsPopupOpen(root))
			GetContext().ClosePopup(root);
		mKit.Remove(root);
	}

	void ParamPicker::Search(std::string_view text) {
		const std::vector<std::string> words = SplitWords(text);
		mShown.clear();
		std::optional<usize> title;
		std::string_view under;
		for (usize i = 0; i < mEntries.size(); ++i) {
			const Entry& entry = mEntries[i];
			if (!entry.param.owner) {
				title = i;
				under = entry.lower;
				continue;
			}
			const bool found = std::ranges::all_of(words, [&](const std::string& word) { return entry.lower.find(word) != std::string::npos || under.find(word) != std::string_view::npos; });
			if (!found)
				continue;
			if (title)
				mShown.push_back(*std::exchange(title, std::nullopt));
			mShown.push_back(i);
		}
		mList->ScrollToTop();
		mList->SetFocus(mShown.size() > 1 ? 1 : 0);
	}

	void ParamPicker::Pick(usize row) {
		if (row >= mShown.size() || !mEntries[mShown[row]].param.owner)
			return;
		mStudio.Later(mLife, [this, param = mEntries[mShown[row]].param] {
			const std::function<void(const ParamRef&)> pick = mOnPick;
			if (!mOptions.stays)
				Close();
			pick(param);
		});
	}

	void ParamPicker::List::Move(i32 rows) {
		const i64 count = (i64)GetRowCount();
		for (i64 row = (i64)mFocus + rows; row >= 0 && row < count; row += rows) {
			if (!mPicker.mEntries[mPicker.mShown[(usize)row]].param.owner)
				continue;
			mFocus = (usize)row;
			Reveal(mFocus);
			return;
		}
	}

	void ParamPicker::List::DrawRow(Painter& painter, usize row, const ui::Rect& area, bool hovered) {
		const Entry& entry = mPicker.mEntries[mPicker.mShown[row]];
		if (!entry.param.owner) {
			painter.Text({area.x + 8.0f, area.y + 2.0f, area.w - 12.0f, area.h - 2.0f}, entry.text, {.size = theme::kFontCaption, .paint = theme::kTextMuted, .weight = 600});
			return;
		}
		if (hovered || row == mFocus)
			painter.Fill(area, hovered ? theme::kHover : theme::kRaised);
		const bool marked = mPicker.mOptions.marked && mPicker.mOptions.marked(entry.param);
		if (marked)
			painter.Icon(Icon::Check, area.x + 12.0f, area.y + area.h / 2.0f, 10.0f, theme::kAccent);
		painter.Text({area.x + 22.0f, area.y, area.w - 28.0f, area.h}, entry.text, {.size = theme::kFontBody, .paint = marked ? theme::kAccent : theme::kText});
	}
}
