#pragma once

#include "Base/Types.h"

#include <unordered_set>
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
		bool Contains(ID id) const { return mSet.contains(id); }

		void Clear() { Set({}); }
		void Select(ID id) { Set(id ? std::vector<ID>{id} : std::vector<ID>()); }
		void Set(std::vector<ID> items, ID focus = {}) {
			mItems = std::move(items);
			mSet.clear();
			std::erase_if(mItems, [this](ID id) { return !mSet.insert(id).second; });
			mFocus = Contains(focus) ? focus : mItems.empty() ? ID() : mItems.front();
		}
		void Add(ID id) {
			if (mSet.insert(id).second)
				mItems.push_back(id);
			mFocus = id;
		}
		void Toggle(ID id) {
			if (!Contains(id)) {
				Add(id);
				return;
			}
			mSet.erase(id);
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
			std::erase_if(mItems, [&](ID id) { return !exists(id) && mSet.erase(id); });
			if (!Contains(mFocus))
				mFocus = mItems.empty() ? ID() : mItems.back();
		}

		bool operator==(const Selection& other) const { return mItems == other.mItems && mFocus == other.mFocus; }
	private:
		std::vector<ID> mItems;
		std::unordered_set<ID> mSet;
		ID mFocus;
	};
}
