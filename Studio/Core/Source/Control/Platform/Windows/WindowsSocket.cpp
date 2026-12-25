#include "Control/Socket.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>

#include <ws2tcpip.h>

#include <algorithm>
#include <vector>

namespace daw {
	namespace {
		sockaddr_in MakeAddress(u16 port) {
			sockaddr_in address = {};
			address.sin_family = AF_INET;
			address.sin_port = htons(port);
			address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			return address;
		}

		i64 GetCount(int result) {
			return result >= 0 ? result : WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;
		}

		std::intptr_t MakeSocket() {
			static const int sStarted = [] {
				WSADATA data;
				return WSAStartup(MAKEWORD(2, 2), &data);
			}();
			return sStarted == 0 ? (std::intptr_t)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) : (std::intptr_t)INVALID_SOCKET;
		}
	}

	Socket::~Socket() {
		if (mHandle != kNone)
			closesocket((SOCKET)mHandle);
	}

	Socket Socket::Listen(u16 port) {
		Socket listener(MakeSocket());
		const sockaddr_in address = MakeAddress(port);
		const BOOL alone = TRUE;
		setsockopt((SOCKET)listener.mHandle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&alone, sizeof(alone));
		if (!listener || bind((SOCKET)listener.mHandle, (const sockaddr*)&address, sizeof(address)) != 0 || listen((SOCKET)listener.mHandle, 8) != 0)
			return {};
		return listener;
	}

	Socket Socket::Connect(u16 port) {
		Socket socket(MakeSocket());
		const sockaddr_in address = MakeAddress(port);
		return connect((SOCKET)socket.mHandle, (const sockaddr*)&address, sizeof(address)) == 0 ? std::move(socket) : Socket();
	}

	void Socket::Wait(std::span<const Socket* const> sockets, u32 milliseconds) {
		std::vector<WSAPOLLFD> polls;
		for (const Socket* socket : sockets)
			polls.push_back({(SOCKET)socket->mHandle, POLLRDNORM, 0});
		WSAPoll(polls.data(), (ULONG)polls.size(), (INT)milliseconds);
	}

	u16 Socket::GetPort() const {
		sockaddr_in address = {};
		int size = sizeof(address);
		getsockname((SOCKET)mHandle, (sockaddr*)&address, &size);
		return ntohs(address.sin_port);
	}

	bool Socket::IsReadable(u32 milliseconds) const {
		WSAPOLLFD poll = {(SOCKET)mHandle, POLLRDNORM, 0};
		return WSAPoll(&poll, 1, (INT)milliseconds) != 0;
	}

	Socket Socket::Accept() const {
		Socket socket((std::intptr_t)accept((SOCKET)mHandle, nullptr, nullptr));
		const BOOL now = TRUE;
		u_long nonBlocking = 1;
		setsockopt((SOCKET)socket.mHandle, IPPROTO_TCP, TCP_NODELAY, (const char*)&now, sizeof(now));
		ioctlsocket((SOCKET)socket.mHandle, FIONBIO, &nonBlocking);
		return socket;
	}

	i64 Socket::Receive(std::span<char> out) const {
		const int count = recv((SOCKET)mHandle, out.data(), (int)out.size(), 0);
		return count == 0 ? -1 : GetCount(count);
	}

	i64 Socket::Send(std::string_view text) const {
		return GetCount(send((SOCKET)mHandle, text.data(), (int)std::min<usize>(text.size(), 1 << 20), 0));
	}
}
