#pragma once

#include "App/View.h"

#include <optional>
#include <string>

namespace daw {
	class TrackDrop : View {
	public:
		explicit TrackDrop(Studio& studio) : View(studio) {}

		std::string Describe(TrackID track) const;
		void Drop(TrackID track, std::optional<f64> beat);

		std::string DescribeDevice(OwnerID owner) const;
		void DropDevice(OwnerID owner, usize index);

		void Add(const Ref<Device>& device, const Workspace::Slot& slot);
	private:
		bool IsCopying() const { return HasFlag(mKit.GetContext().GetPointerMods(), KeyMod::Ctrl); }
		Ref<Device> MakeDevice() const;
	};
}
