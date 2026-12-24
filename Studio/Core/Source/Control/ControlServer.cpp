#include "Control/ControlServer.h"

#include "Base/Log.h"

#include <algorithm>
#include <chrono>
#include <format>

namespace daw {
	namespace {
		constexpr usize kMostClients = 16;
		constexpr usize kLongestLine = 64 << 20;
		constexpr std::chrono::milliseconds kPatience(2);
		constexpr std::chrono::milliseconds kLongest(8);
	}

	struct ControlServer::Client {
		Socket socket;
		std::thread thread;
		std::atomic<bool> leave{false};
		std::atomic<bool> closed{false};

		~Client() {
			leave = true;
			if (thread.joinable())
				thread.join();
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
		mListener.join();
		mSocket = {};
		std::vector<std::shared_ptr<Client>> clients;
		{
			const std::lock_guard lock(mMutex);
			clients.swap(mClients);
			mLines.clear();
		}
		for (const std::shared_ptr<Client>& client : clients)
			client->leave = true;
		clients.clear();
		mPort = 0;
	}

	u32 ControlServer::GetClientCount() const {
		const std::lock_guard lock(mMutex);
		return (u32)std::ranges::count_if(mClients, [](const std::shared_ptr<Client>& client) { return !client->closed; });
	}

	void ControlServer::Listen() {
		while (!mStopping) {
			Socket socket = mSocket.IsReadable(50) ? mSocket.Accept() : Socket();
			const std::lock_guard lock(mMutex);
			if (!socket || mClients.size() >= kMostClients)
				continue;
			const std::shared_ptr<Client>& client = mClients.emplace_back(std::make_shared<Client>());
			client->socket = std::move(socket);
			client->thread = std::thread([this, &client = *client] { Receive(client); });
		}
	}

	void ControlServer::Receive(Client& client) {
		std::string pending;
		std::vector<char> buffer(64 << 10);
		bool started = false;
		while (!client.leave) {
			if (!client.socket.IsReadable(50))
				continue;
			const i64 count = client.socket.Receive(buffer);
			if (count <= 0)
				break;
			pending.append(buffer.data(), (usize)count);
			// web pages can post here (HTTP never starts with '{')
			if (!started && pending.front() != '{')
				break;
			started = true;
			if (pending.size() > kLongestLine)
				break;
			usize begin = 0;
			for (usize end = pending.find('\n'); end != std::string::npos; end = pending.find('\n', begin)) {
				std::string line = pending.substr(begin, end - begin);
				begin = end + 1;
				if (line.ends_with('\r'))
					line.pop_back();
				if (line.empty())
					continue;
				const std::lock_guard lock(mMutex);
				const auto self = std::ranges::find(mClients, &client, &std::shared_ptr<Client>::get);
				if (self == mClients.end())
					return;
				mLines.push_back({*self, std::move(line)});
				mArrived.notify_one();
			}
			pending.erase(0, begin);
		}
		client.closed = true;
	}

	std::vector<ControlServer::Line> ControlServer::Take(bool wait) {
		std::unique_lock lock(mMutex);
		if (wait)
			mArrived.wait_for(lock, kPatience, [this] { return !mLines.empty(); });
		return std::exchange(mLines, {});
	}

	void ControlServer::DropClosed() {
		std::vector<std::shared_ptr<Client>> closed;
		const std::lock_guard lock(mMutex);
		for (const std::shared_ptr<Client>& client : mClients) {
			const bool waits = std::ranges::any_of(mLines, [&](const Line& line) { return line.client == client; });
			if (client->closed && !waits)
				closed.push_back(client);
		}
		std::erase_if(mClients, [&](const std::shared_ptr<Client>& client) { return std::ranges::find(closed, client) != closed.end(); });
	}

	void ControlServer::Pump(const std::function<std::string(const std::string& line)>& answer) {
		if (!IsRunning() || mPumping)
			return;
		mPumping = true;
		const auto until = std::chrono::steady_clock::now() + kLongest;
		for (std::vector<Line> lines = Take(false); !lines.empty(); lines = std::chrono::steady_clock::now() < until ? Take(true) : std::vector<Line>()) {
			for (const Line& line : lines) {
				if (const std::string text = answer(line.text); !text.empty() && !line.client->socket.Send(text + "\n"))
					line.client->leave = true;
			}
		}
		DropClosed();
		mPumping = false;
	}
}
