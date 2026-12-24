#pragma once

#include "Base/Types.h"

#include <compare>
#include <functional>

namespace daw {
	u64 AllocateID();

	template <typename Tag>
	struct ID {
		u64 value = 0;

		static ID New() { return {AllocateID()}; }
		explicit operator bool() const { return value != 0; }
		auto operator<=>(const ID&) const = default;
	};

	using TrackID = ID<struct TrackTag>;
	using ClipID = ID<struct ClipTag>;
	using SequenceID = ID<struct SequenceTag>;
	using NoteID = ID<struct NoteTag>;
	using PointID = ID<struct PointTag>;
	using DeviceID = ID<struct DeviceTag>;
	using ChainID = ID<struct ChainTag>;

	struct OwnerID {
		u64 value = 0;

		OwnerID() = default;
		OwnerID(TrackID id) : value(id.value) {}
		OwnerID(ChainID id) : value(id.value) {}
		OwnerID(DeviceID id) : value(id.value) {}
		explicit operator bool() const { return value != 0; }
		auto operator<=>(const OwnerID&) const = default;
	};
}

template <typename Tag>
struct std::hash<daw::ID<Tag>> {
	std::size_t operator()(const daw::ID<Tag>& id) const noexcept { return std::hash<daw::u64>()(id.value); }
};

template <>
struct std::hash<daw::OwnerID> {
	std::size_t operator()(const daw::OwnerID& id) const noexcept { return std::hash<daw::u64>()(id.value); }
};
