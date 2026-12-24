#pragma once

#include "Base/Types.h"

#include <span>
#include <string_view>
#include <utility>

namespace daw {
	class Socket {
	public:
		Socket() = default;
		~Socket();
		Socket(Socket&& other) noexcept : mHandle(std::exchange(other.mHandle, kNone)) {}
		Socket& operator=(Socket&& other) noexcept {
			Socket old(std::move(*this));
			mHandle = std::exchange(other.mHandle, kNone);
			return *this;
		}

		static Socket Listen(u16 port);
		static Socket Connect(u16 port);

		explicit operator bool() const { return mHandle != kNone; }
		u16 GetPort() const;
		bool IsReadable(u32 milliseconds) const;
		Socket Accept() const;
		i64 Receive(std::span<char> out) const;
		bool Send(std::string_view text) const;
	private:
		static constexpr std::intptr_t kNone = -1;
		explicit Socket(std::intptr_t handle) : mHandle(handle) {}

		std::intptr_t mHandle = kNone;
	};
}
