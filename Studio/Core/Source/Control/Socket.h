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

		// blocks until 1 of them is readable
		static void Wait(std::span<const Socket* const> sockets, u32 milliseconds);

		explicit operator bool() const { return mHandle != kNone; }
		u16 GetPort() const;
		bool IsReadable(u32 milliseconds) const;
		// Receive/Send of the result don't block
		Socket Accept() const;
		// count, 0 = nothing right now, -1 = closed
		i64 Receive(std::span<char> out) const;
		i64 Send(std::string_view text) const;
	private:
		static constexpr std::intptr_t kNone = -1;
		explicit Socket(std::intptr_t handle) : mHandle(handle) {}

		std::intptr_t mHandle = kNone;
	};
}
