#pragma once

#include "Base/Background.h"
#include "Base/File.h"
#include "Media/Sample.h"

#include <string>
#include <unordered_map>
#include <unordered_set>

namespace daw {
	class SampleStore {
	public:
		explicit SampleStore(Background& background) : mBackground(background) {}

		enum class State : u8 {
			Loading,
			Ready,
			Missing
		};
		struct Entry {
			State state = State::Loading;
			Ref<Sample> sample;
			std::string error;
		};

		const Entry& Request(const std::string& path);
		const Entry& Load(const std::string& path);

		u64 GetRevision() const { return mRevision; }

		// loads new/changed files
		void Refresh(const std::string& path);
		bool IsLoading(const std::string& path) const;
		void Refresh();
		void Trim(const std::unordered_set<std::string>& used);
	private:
		struct Slot {
			Entry entry;
			FileStamp stamp;
			u64 load = 0;
			bool loading = false;
		};
		struct Loaded {
			Entry entry;
			FileStamp stamp;
		};

		static Loaded Read(const std::string& path);
		void Start(const std::string& path, Slot& slot);

		Background& mBackground;
		std::unordered_map<std::string, Slot> mSlots;
		u64 mLoads = 0;
		u64 mRevision = 0;
	};
}
