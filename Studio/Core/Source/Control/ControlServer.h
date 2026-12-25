#pragma once

#include "Base/Status.h"
#include "Base/Types.h"
#include "Control/Socket.h"

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace daw {
	class ControlServer {
	public:
		static constexpr u16 kPort = 8420;

		ControlServer() = default;
		~ControlServer() { Stop(); }
		ControlServer(const ControlServer&) = delete;
		ControlServer& operator=(const ControlServer&) = delete;

		Status Start(u16 port = kPort);
		void Stop();
		bool IsRunning() const { return mListener.joinable(); }
		u16 GetPort() const { return mPort; }
		u32 GetClientCount() const;

		// nullopt = ask again in the next Pump
		void Pump(const std::function<std::optional<std::string>(const std::string& line)>& answer);
	private:
		struct Client;
		struct Line {
			std::shared_ptr<Client> client;
			std::string text;
		};
		void Listen();
		void Accept();
		bool Receive(const std::shared_ptr<Client>& client);
		std::optional<Line> Take();
		void Flush();
		void DropClosed();

		std::thread mListener;
		Socket mSocket;
		u16 mPort = 0;
		mutable std::mutex mMutex;
		std::deque<Line> mLines;
		std::vector<std::shared_ptr<Client>> mClients;
		std::atomic<bool> mStopping{false};
		bool mPumping = false;
	};
}
