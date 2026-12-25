#include "Control/ControlServer.h"

#include "Base/Log.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <iterator>

namespace daw {
	namespace {
		constexpr usize kMostClients = 16;
		constexpr usize kLongestLine = 64 << 20;
		constexpr usize kMostUnsent = 64 << 20;
		constexpr std::chrono::milliseconds kPatience(2);
		constexpr std::chrono::milliseconds kLongest(8);
	}

	struct ControlServer::Client {
		Socket socket;
		std::atomic<bool> leave{false};
		std::atomic<bool> closed{false};
		std::string received;
		bool started = false;
		std::string unsent;
		usize sent = 0;

		bool Flush() {
			i64 count = 1;
			while (count > 0 && sent < unsent.size()) {
				count = socket.Send(std::string_view(unsent).substr(sent));
				sent += (usize)std::max<i64>(count, 0);
			}
			if (sent * 2 > unsent.size()) {
				unsent.erase(0, sent);
				sent = 0;
			}
			return count >= 0 && unsent.size() - sent < kMostUnsent;
		}
	};

	Status ControlServer::Start(u16 port) {
		if (IsRunning())
			return {};
		mSocket = Socket::Listen(port);
		if (!mSocket)
			return Status::Error(std::format("couldn't start the control channel. Port {} is used by another app", port));
		mPort = mSocket.GetPort();
		mStopping = false;
		mListener = std::thread([this] { Listen(); });
		LogInfo("control channel listening on port {}", mPort);
		return {};
	}

	void ControlServer::Stop() {
		if (!IsRunning())
			return;
		mStopping = true;
		// wakes the listener
		const Socket knock = Socket::Connect(mPort);
		mListener.join();
		mSocket = {};
		const std::lock_guard lock(mMutex);
		mClients.clear();
		mLines.clear();
		mPort = 0;
	}

	u32 ControlServer::GetClientCount() const {
		const std::lock_guard lock(mMutex);
		return (u32)std::ranges::count_if(mClients, [](const std::shared_ptr<Client>& client) { return !client->closed; });
	}

	void ControlServer::Listen() {
		while (!mStopping) {
			std::vector<std::shared_ptr<Client>> clients;
			{
				const std::lock_guard lock(mMutex);
				std::ranges::copy_if(mClients, std::back_inserter(clients), [](const std::shared_ptr<Client>& client) { return !client->closed; });
			}
			std::vector<const Socket*> sockets = {&mSocket};
			for (const std::shared_ptr<Client>& client : clients)
				sockets.push_back(&client->socket);
			Socket::Wait(sockets, 50);
			if (mStopping)
				return;
			for (const std::shared_ptr<Client>& client : clients)
				client->closed = client->leave || (client->socket.IsReadable(0) && !Receive(client));
			if (mSocket.IsReadable(0))
				Accept();
		}
	}

	void ControlServer::Accept() {
		Socket socket = mSocket.Accept();
		const std::lock_guard lock(mMutex);
		if (socket && mClients.size() < kMostClients)
			mClients.emplace_back(std::make_shared<Client>())->socket = std::move(socket);
	}

	bool ControlServer::Receive(const std::shared_ptr<Client>& client) {
		std::array<char, 64 << 10> buffer;
		const i64 count = client->socket.Receive(buffer);
		if (count <= 0)
			return count == 0;
		std::string& text = client->received;
		const usize known = text.size();
		text.append(buffer.data(), (usize)count);
		// web pages can post here (HTTP never starts with '{')
		if (!client->started && text.front() != '{')
			return false;
		client->started = true;
		usize begin = 0;
		for (usize end = text.find('\n', known); end != std::string::npos; end = text.find('\n', begin)) {
			std::string line = text.substr(begin, end - begin);
			begin = end + 1;
			if (line.ends_with('\r'))
				line.pop_back();
			if (line.empty())
				continue;
			const std::lock_guard lock(mMutex);
			mLines.push_back({client, std::move(line)});
		}
		text.erase(0, begin);
		return text.size() <= kLongestLine;
	}

	std::optional<ControlServer::Line> ControlServer::Take() {
		const std::lock_guard lock(mMutex);
		if (mLines.empty())
			return std::nullopt;
		Line line = std::move(mLines.front());
		mLines.pop_front();
		return line;
	}

	void ControlServer::Flush() {
		const std::lock_guard lock(mMutex);
		for (const std::shared_ptr<Client>& client : mClients) {
			if (!client->unsent.empty() && !client->leave && !client->Flush())
				client->leave = true;
		}
	}

	void ControlServer::DropClosed() {
		std::vector<std::shared_ptr<Client>> closed;
		const std::lock_guard lock(mMutex);
		for (const std::shared_ptr<Client>& client : mClients) {
			const bool waits = std::ranges::any_of(mLines, [&](const Line& line) { return line.client == client; });
			if (client->closed && (client->leave || (!waits && client->unsent.empty())))
				closed.push_back(client);
		}
		std::erase_if(mClients, [&](const std::shared_ptr<Client>& client) { return std::ranges::find(closed, client) != closed.end(); });
	}

	void ControlServer::Pump(const std::function<std::optional<std::string>(const std::string& line)>& answer) {
		if (!IsRunning() || mPumping)
			return;
		mPumping = true;
		const auto start = std::chrono::steady_clock::now();
		auto until = start;
		do {
			if (std::optional<Line> line = Take()) {
				const std::optional<std::string> text = answer(line->text);
				if (!text) {
					const std::lock_guard lock(mMutex);
					mLines.push_front(std::move(*line));
					break;
				}
				if (!text->empty() && !line->client->leave)
					line->client->unsent += *text + "\n";
				until = std::min(std::chrono::steady_clock::now() + kPatience, start + kLongest);
			} else if (until > start) {
				// a timed wait can take 15 ms on Windows
				std::this_thread::yield();
			}
			Flush();
		} while (std::chrono::steady_clock::now() < until);
		DropClosed();
		mPumping = false;
	}
}
