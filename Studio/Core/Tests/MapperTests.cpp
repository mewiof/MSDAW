#include "Devices/DeviceParams.h"
#include "SessionRig.h"

namespace daw::test {
	namespace {
		struct MapperTest : ::testing::Test {
			SessionRig rig;
			TrackID track = rig.AddTrack();
			DeviceID rack = rig.AddDevice(track, "Rack");
			DeviceID inner = rig.AddDevice(find::DeviceByID(rig.Get(), rack).device->GetRack()->chains.front()->id, "BitCrusher");
			DeviceID modulator = rig.AddDevice(track, "Modulator");
			ParamRef bits = {inner, bitcrusher::Bits, {}};
			ParamRef drive = {inner, bitcrusher::Drive, {}};
			ParamRef volume = {track, (ParamKey)MixerParam::Volume, {}};
			Mapper& mapper = rig.session.GetMapper();

			std::string GetMappings() {
				std::string text;
				for (const Mapping& mapping : find::DeviceByID(rig.Get(), rack).device->GetRack()->mappings)
					text += std::format("{}:{} ", mapping.macro, rig.session.GetControls().GetName(mapping.target));
				return text;
			}
			std::string GetTargets() {
				std::string text;
				for (const ModulatorTarget& target : find::DeviceByID(rig.Get(), modulator).device->GetModulator()->targets)
					text += std::format("{} {}..{} ", rig.session.GetControls().GetName(target.param), target.minimum, target.maximum);
				return text;
			}
		};
	}

	TEST_F(MapperTest, MapsInBothOrders) {
		EXPECT_FALSE(mapper.Offer(bits));
		mapper.Start(rack);
		EXPECT_TRUE(mapper.Offer(bits));
		EXPECT_EQ(mapper.GetOffered(), bits);
		EXPECT_EQ(GetMappings(), "");
		mapper.PressMacro(2);
		EXPECT_EQ(GetMappings(), "2:Bits ");
		EXPECT_FALSE(mapper.GetOffered().owner);

		mapper.PressMacro(5);
		EXPECT_EQ(mapper.GetArmed(), 5u);
		mapper.Offer(drive);
		mapper.Offer(bits);
		EXPECT_EQ(GetMappings(), "5:Drive 5:Bits ");
		const usize step = rig.GetStep();
		mapper.Offer(bits);
		EXPECT_EQ(rig.GetStep(), step);
		mapper.PressMacro(5);
		EXPECT_EQ(mapper.GetArmed(), kMacroCount);
	}

	TEST_F(MapperTest, RackOnlyMapsInnerControls) {
		mapper.Start(rack);
		EXPECT_FALSE(mapper.Offer(volume));
		EXPECT_FALSE(mapper.Offer({rack, 0, {}}));
		EXPECT_FALSE(mapper.GetOffered().owner);
	}

	TEST_F(MapperTest, ModulatorMapsImmediately) {
		mapper.Start(modulator);
		EXPECT_TRUE(mapper.Offer(volume));
		EXPECT_TRUE(mapper.Offer(drive));
		EXPECT_TRUE(mapper.Offer(drive));
		EXPECT_EQ(GetTargets(), "Volume -60..6 Drive 0..30 ");
		EXPECT_FALSE(mapper.Offer({modulator, modulator::Depth, {}}));
		EXPECT_FALSE(mapper.Offer({rig.Get().master->id, (ParamKey)MixerParam::BPM, {}}));
	}

	TEST_F(MapperTest, MarksControls) {
		using Mark = Mapper::Mark;
		EXPECT_EQ(mapper.GetMark(bits), Mark::None);
		mapper.Start(rack);
		EXPECT_EQ(mapper.GetMark(bits), Mark::Open);
		EXPECT_EQ(mapper.GetMark(volume), Mark::None);
		mapper.Offer(bits);
		EXPECT_EQ(mapper.GetMark(bits), Mark::Offered);
		mapper.PressMacro(0);
		EXPECT_EQ(mapper.GetMark(bits), Mark::Mapped);
		EXPECT_EQ(mapper.GetMark(drive), Mark::Open);

		mapper.Start(modulator);
		EXPECT_EQ(mapper.GetMark(volume), Mark::Open);
		mapper.Offer(volume);
		EXPECT_EQ(mapper.GetMark(volume), Mark::Mapped);
		EXPECT_EQ(mapper.GetMark({modulator, modulator::Depth, {}}), Mark::None);
	}

	TEST_F(MapperTest, MapsTurnedKnobs) {
		rig.session.GetControls().Set(drive, 3.0);
		rig.Tick();
		mapper.Start(modulator);
		rig.Tick();
		EXPECT_EQ(GetTargets(), "");
		rig.session.GetControls().Drag(this, bits, 8.0);
		rig.Tick();
		EXPECT_EQ(GetTargets(), "");
		rig.GetDocument().EndDrag();
		rig.Tick();
		EXPECT_EQ(GetTargets(), "Bits 1..24 ");
		rig.GetDocument().Undo();
		EXPECT_EQ(GetTargets(), "");
		EXPECT_EQ(rig.session.GetControls().GetValue(bits), 8.0);
	}

	TEST_F(MapperTest, ClickDoesntOfferOlderEdit) {
		mapper.Start(rack);
		rig.session.GetControls().Set(drive, 3.0);
		rig.Tick();
		mapper.Offer(bits);
		rig.Tick();
		EXPECT_EQ(mapper.GetOffered(), bits);
	}

	TEST_F(MapperTest, SameKnobIsOfferedAgain) {
		mapper.Start(rack);
		for (const f64 value : {3.0, 6.0}) {
			rig.session.GetControls().Set(drive, value);
			rig.Tick();
			EXPECT_EQ(mapper.GetOffered(), drive);
			mapper.PressMacro(value > 4.0 ? 1 : 0);
		}
		EXPECT_EQ(GetMappings(), "1:Drive ");
	}

	HIDDEN_TEST(PluginMapperTest, SamePluginKnobIsOfferedAgain) {
		SessionRig rig;
		const DeviceID rack = rig.AddDevice(rig.AddTrack(), "Rack");
		const DeviceID plugin = rig.AddPlugin(find::DeviceByID(rig.Get(), rack).device->GetRack()->chains.front()->id, VST2("TestVST2"));
		rig.Settle();
		Mapper& mapper = rig.session.GetMapper();
		mapper.Start(rack);
		for (const f64 value : {0.1, 0.9}) {
			rig.Do(plugin, TestPluginAct::Edit, 1, value);
			rig.Tick(60);
			EXPECT_EQ(mapper.GetOffered(), rig.GetParam(plugin, 1)) << value;
			mapper.PressMacro(0);
		}
	}

	TEST_F(MapperTest, EndsWithDevice) {
		mapper.Start(rack);
		rig.Apply([&](Draft& draft) { edits::RemoveDevices(draft, {rack}); });
		rig.Tick();
		EXPECT_FALSE(mapper.GetDevice());
		mapper.Start(modulator);
		rig.session.New();
		EXPECT_FALSE(mapper.GetDevice());
	}
}
