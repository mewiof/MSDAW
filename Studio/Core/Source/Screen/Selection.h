#pragma once

#include "Base/Types.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace daw {
	template <typename ID>
	class Selection {
	public:
		const std::vector<ID>& Get() const { return mItems; }
		ID GetFocus() const { return mFocus; }
		bool IsEmpty() const { return mItems.empty(); }
		usize GetCount() const { return mItems.size(); }
		bool Contains(ID id) const { return std::ranges::find(mItems, id) != mItems.end(); }

		void Clear() { Set({}); }
		void Select(ID id) { Set(id ? std::vector<ID>{id} : std::vector<ID>()); }
		void Set(std::vector<ID> items, ID focus = {}) {
			mItems = std::move(items);
			mFocus = Contains(focus) ? focus : mItems.empty() ? ID() : mItems.front();
		}
		void Add(ID id) {
			if (!Contains(id))
				mItems.push_back(id);
			mFocus = id;
		}
		void Toggle(ID id) {
			if (!Contains(id)) {
				Add(id);
				return;
			}
			std::erase(mItems, id);
			if (mFocus == id)
				mFocus = mItems.empty() ? ID() : mItems.back();
		}
		void Focus(ID id) {
			if (Contains(id))
				mFocus = id;
		}
		template <typename Exists>
		void Prune(Exists&& exists) {
			std::erase_if(mItems, [&](ID id) { return !exists(id); });
			if (!Contains(mFocus))
				mFocus = mItems.empty() ? ID() : mItems.back();
		}

		bool operator==(const Selection&) const = default;
	private:
		std::vector<ID> mItems;
		ID mFocus;
	};
}
