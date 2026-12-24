#include "Control/Socket.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>

namespace daw {
	namespace {
		sockaddr_in MakeAddress(u16 port) {
			sockaddr_in address = {};
			address.sin_family = AF_INET;
			address.sin_port = htons(port);
			address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			return address;
		}

		int MakeSocket() {
			return socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
		}
	}

	Socket::~Socket() {
		if (mHandle != kNone)
			close((int)mHandle);
	}

	Socket Socket::Listen(u16 port) {
		Socket listener(MakeSocket());
		const sockaddr_in address = MakeAddress(port);
		const int again = 1;
		setsockopt((int)listener.mHandle, SOL_SOCKET, SO_REUSEADDR, &again, sizeof(again));
		if (!listener || bind((int)listener.mHandle, (const sockaddr*)&address, sizeof(address)) != 0 || listen((int)listener.mHandle, 8) != 0)
			return {};
		return listener;
	}

	Socket Socket::Connect(u16 port) {
		Socket socket(MakeSocket());
		const sockaddr_in address = MakeAddress(port);
		return connect((int)socket.mHandle, (const sockaddr*)&address, sizeof(address)) == 0 ? std::move(socket) : Socket();
	}

	u16 Socket::GetPort() const {
		sockaddr_in address = {};
		socklen_t size = sizeof(address);
		getsockname((int)mHandle, (sockaddr*)&address, &size);
		return ntohs(address.sin_port);
	}

	bool Socket::IsReadable(u32 milliseconds) const {
		pollfd wait = {(int)mHandle, POLLIN, 0};
		return poll(&wait, 1, (int)milliseconds) > 0;
	}

	Socket Socket::Accept() const {
		Socket socket(accept4((int)mHandle, nullptr, nullptr, SOCK_CLOEXEC));
		const int now = 1;
		const timeval longest = {2, 0};
		setsockopt((int)socket.mHandle, IPPROTO_TCP, TCP_NODELAY, &now, sizeof(now));
		setsockopt((int)socket.mHandle, SOL_SOCKET, SO_SNDTIMEO, &longest, sizeof(longest));
		return socket;
	}

	i64 Socket::Receive(std::span<char> out) const {
		ssize_t count = 0;
		do {
			count = recv((int)mHandle, out.data(), out.size(), 0);
		} while (count < 0 && errno == EINTR);
		return count;
	}

	bool Socket::Send(std::string_view text) const {
		while (!text.empty()) {
			const ssize_t sent = send((int)mHandle, text.data(), text.size(), MSG_NOSIGNAL);
			if (sent < 0 && errno == EINTR)
				continue;
			if (sent <= 0)
				return false;
			text.remove_prefix((usize)sent);
		}
		return true;
	}
}
