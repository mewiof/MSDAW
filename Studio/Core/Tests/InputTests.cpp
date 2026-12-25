#include "Input/MIDIInput.h"

#include <gtest/gtest.h>

#include <set>

namespace daw::test {
	namespace {
		class FakePorts {
		public:
			void Follow(const std::vector<MIDIPort::Device>& devices) {
				mList.Follow(devices, [this](const MIDIPort::Device& device) -> std::shared_ptr<void> {
					++tries;
					if (busy.contains(device.id))
						return nullptr;
					open.push_back(device.id);
					return std::shared_ptr<void>(new u32(device.id), [this](u32* id) {
						std::erase(open, *id);
						delete id;
					});
				});
			}
			std::vector<std::string> GetOpen() const { return mList.GetOpen(); }

			std::vector<u32> open;
			std::set<u32> busy;
			u32 tries = 0;
		private:
			PortList mList;
		};
	}

	TEST(PortListTest, FollowsDevices) {
		FakePorts ports;
		ports.Follow({{"Keys", 0}, {"Pads", 1}});
		EXPECT_EQ(ports.GetOpen(), (std::vector<std::string>{"Keys", "Pads"}));
		ports.Follow({{"Keys", 0}, {"Pads", 1}});
		EXPECT_EQ(ports.tries, 2u);
		ports.Follow({{"Pads", 0}});
		EXPECT_EQ(ports.tries, 2u);
		EXPECT_EQ(ports.open, (std::vector<u32>{1}));
		EXPECT_EQ(ports.GetOpen(), (std::vector<std::string>{"Pads"}));
	}

	TEST(PortListTest, OpensDevicesWithSameName) {
		FakePorts ports;
		ports.Follow({{"Keys", 0}, {"Keys", 1}, {"Pads", 2}});
		EXPECT_EQ(ports.open, (std::vector<u32>{0, 1, 2}));
		ports.Follow({{"Keys", 0}, {"Pads", 1}});
		EXPECT_EQ(ports.open, (std::vector<u32>{2, 0}));
		EXPECT_EQ(ports.GetOpen(), (std::vector<std::string>{"Keys", "Pads"}));
	}

	TEST(PortListTest, RetriesBusyDevices) {
		FakePorts ports;
		ports.busy = {0};
		ports.Follow({{"Keys", 0}, {"Pads", 1}});
		EXPECT_EQ(ports.GetOpen(), (std::vector<std::string>{"Pads"}));
		ports.Follow({{"Keys", 0}, {"Pads", 1}});
		EXPECT_EQ(ports.tries, 3u);
		ports.busy.clear();
		ports.Follow({{"Keys", 0}, {"Pads", 1}});
		EXPECT_EQ(ports.GetOpen(), (std::vector<std::string>{"Keys", "Pads"}));
		EXPECT_EQ(ports.tries, 4u);
	}
}
