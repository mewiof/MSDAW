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

		void Refresh();
		void Trim(const std::unordered_set<std::string>& used);
	private:
		struct Slot {
			Entry entry;
			FileStamp stamp;
			u64 load = 0;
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
