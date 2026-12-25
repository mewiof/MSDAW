#include "Media/SampleStore.h"

#include "Base/Log.h"
#include "Base/Text.h"
#include "Media/Decoder.h"

namespace daw {
	SampleStore::Loaded SampleStore::Read(const std::string& path) {
		Loaded loaded;
		const std::filesystem::path file = TextPath(path);
		loaded.stamp = GetFileStamp(file);
		auto sample = std::make_shared<Sample>();
		const Status status = LoadSample(file, *sample);
		loaded.entry.state = status ? State::Ready : State::Missing;
		loaded.entry.error = status.message;
		if (status)
			loaded.entry.sample = std::move(sample);
		else
			LogWarning("{}", status.message);
		return loaded;
	}

	void SampleStore::Start(const std::string& path, Slot& slot) {
		slot.load = ++mLoads;
		slot.loading = true;
		mBackground.Run([path] { return Read(path); }, [this, path, load = slot.load](Loaded loaded) {
			const auto found = mSlots.find(path);
			if (found == mSlots.end() || found->second.load != load)
				return;
			found->second = {std::move(loaded.entry), loaded.stamp, load, false};
			++mRevision;
		});
	}

	const SampleStore::Entry& SampleStore::Request(const std::string& path) {
		const auto [slot, isNew] = mSlots.try_emplace(path);
		if (isNew)
			Start(path, slot->second);
		return slot->second.entry;
	}

	const SampleStore::Entry& SampleStore::Load(const std::string& path) {
		Slot& slot = mSlots[path];
		if (slot.entry.state == State::Loading || GetFileStamp(TextPath(path)) != slot.stamp) {
			Loaded loaded = Read(path);
			slot = {std::move(loaded.entry), loaded.stamp, ++mLoads, false};
			++mRevision;
		}
		return slot.entry;
	}

	void SampleStore::Refresh(const std::string& path) {
		Slot& slot = mSlots[path];
		if (!slot.loading && (slot.entry.state == State::Loading || GetFileStamp(TextPath(path)) != slot.stamp))
			Start(path, slot);
	}

	bool SampleStore::IsLoading(const std::string& path) const {
		const auto slot = mSlots.find(path);
		return slot != mSlots.end() && slot->second.loading;
	}

	void SampleStore::Refresh() {
		for (const auto& [path, slot] : mSlots)
			Refresh(path);
	}

	void SampleStore::Trim(const std::unordered_set<std::string>& used) {
		std::erase_if(mSlots, [&](const auto& entry) { return !used.contains(entry.first); });
	}
}
