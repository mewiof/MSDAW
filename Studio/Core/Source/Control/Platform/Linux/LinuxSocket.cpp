#include "Control/Socket.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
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

		int MakeSocket() {
			return socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
		}

		template <typename Call>
		i64 GetCount(Call&& call) {
			ssize_t count = 0;
			do {
				count = call();
			} while (count < 0 && errno == EINTR);
			return count >= 0 ? count : errno == EAGAIN || errno == EWOULDBLOCK ? 0 : -1;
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

	void Socket::Wait(std::span<const Socket* const> sockets, u32 milliseconds) {
		std::vector<pollfd> polls;
		for (const Socket* socket : sockets)
			polls.push_back({(int)socket->mHandle, POLLIN, 0});
		poll(polls.data(), polls.size(), (int)milliseconds);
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
		Socket socket(accept4((int)mHandle, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
		const int now = 1;
		setsockopt((int)socket.mHandle, IPPROTO_TCP, TCP_NODELAY, &now, sizeof(now));
		return socket;
	}

	i64 Socket::Receive(std::span<char> out) const {
		bool closed = false;
		const i64 count = GetCount([&] {
			const ssize_t got = recv((int)mHandle, out.data(), out.size(), 0);
			closed = got == 0;
			return got;
		});
		return closed ? -1 : count;
	}

	i64 Socket::Send(std::string_view text) const {
		return GetCount([&] { return send((int)mHandle, text.data(), text.size(), MSG_NOSIGNAL); });
	}
}
