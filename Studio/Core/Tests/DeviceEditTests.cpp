#include "Build.h"
#include "Devices/DeviceParams.h"
#include "Edit/Clone.h"
#include "Edit/CurveEdits.h"

#include <gtest/gtest.h>

namespace daw::test {
	using namespace edits;

	struct Racks : Song {
		TrackID track = AddTrack("Bass");
		TrackID other = AddTrack("Lead");

		ChainID FirstChain(DeviceID rack) const { return GetDevice(rack).GetRack()->chains[0]->id; }
		std::string Text(const std::vector<Ref<Device>>& devices) const {
			std::string text;
			for (const Ref<Device>& device : devices) {
				text += (text.empty() ? "" : " ") + device->type;
				if (const Rack* rack = device->GetRack()) {
					for (const Ref<Chain>& chain : rack->chains)
						text += "[" + Text(chain->devices) + "]";
				}
			}
			return text;
		}
		std::string Text() const { return Text(GetTrack(track).devices); }
	};

	TEST(DeviceEdits, DevicesMoveBetweenTracksAndChains) {
		Racks song;
		const DeviceID crusher = song.AddDevice(song.track, "BitCrusher");
		const DeviceID limiter = song.AddDevice(song.track, "Limiter");
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		EXPECT_TRUE(song.Apply([&](Draft& draft) { return MoveDevices(draft, {crusher}, song.FirstChain(rack), 0); }));
		EXPECT_EQ(song.Text(), "Limiter Rack[BitCrusher]");
		EXPECT_TRUE(song.Apply([&](Draft& draft) { return MoveDevices(draft, {limiter}, song.track, 2); }));
		EXPECT_EQ(song.Text(), "Rack[BitCrusher] Limiter");
		EXPECT_TRUE(song.Apply([&](Draft& draft) { return MoveDevices(draft, {rack}, song.other, 0); }));
		EXPECT_EQ(song.Text(), "Limiter");
		EXPECT_EQ(song.Text(song.GetTrack(song.other).devices), "Rack[BitCrusher]");
	}

	TEST(DeviceEdits, RackCantNestItselfOrTooDeep) {
		Racks song;
		const DeviceID outer = song.AddDevice(song.track, "Rack");
		DeviceID rack = outer;
		for (u32 depth = 1; depth < kMaxRackDepth; ++depth)
			rack = song.AddDevice(song.FirstChain(rack), "Rack");
		const ChainID deepest = song.FirstChain(rack);
		EXPECT_EQ(GetDepth(*song.project, deepest), kMaxRackDepth);
		const Ref<Project> before = song.project;
		EXPECT_FALSE(song.Apply([&](Draft& draft) { return InsertDevice(draft, deepest, 0, MakeDevice("Rack")); }));
		EXPECT_FALSE(song.Apply([&](Draft& draft) { return MoveDevices(draft, {outer}, deepest, 0); }));
		EXPECT_EQ(song.project, before);
		EXPECT_TRUE(song.Apply([&](Draft& draft) { return InsertDevice(draft, deepest, 0, MakeDevice("Limiter")); }));
		const DeviceID limiter = find::ChainByID(*song.project, deepest).chain->devices[0]->id;
		EXPECT_FALSE(song.Apply([&](Draft& draft) { return GroupDevices(draft, {limiter}); }));
	}

	TEST(DeviceEdits, GroupAndUngroupAreInverse) {
		Racks song;
		const DeviceID a = song.AddDevice(song.track, "BitCrusher");
		song.AddDevice(song.track, "Phaser");
		const DeviceID c = song.AddDevice(song.track, "Limiter");
		const DeviceID elsewhere = song.AddDevice(song.other, "Analyzer");
		const DeviceID rack = song.Apply([&](Draft& draft) { return GroupDevices(draft, {c, a, elsewhere}); });
		EXPECT_EQ(song.Text(), "Rack[BitCrusher Limiter] Phaser");
		EXPECT_EQ(song.Text(song.GetTrack(song.other).devices), "Analyzer");
		const DeviceIDs released = song.Apply([&](Draft& draft) { return UngroupRack(draft, rack); });
		EXPECT_EQ(released, (DeviceIDs{a, c}));
		EXPECT_EQ(song.Text(), "BitCrusher Limiter Phaser");
	}

	TEST(DeviceEdits, ParallelChainsCantUngroup) {
		Racks song;
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		song.Apply([&](Draft& draft) { AddChain(draft, rack, "Second"); });
		EXPECT_TRUE(song.Apply([&](Draft& draft) { return UngroupRack(draft, rack); }).empty());
		EXPECT_EQ(song.Text(), "Rack[][]");
	}

	TEST(DeviceEdits, ReordersAndDeletesChains) {
		Racks song;
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		song.Apply([&](Draft& draft) { AddChain(draft, rack, "B"); });
		const ChainID c = song.Apply([&](Draft& draft) { return AddChain(draft, rack, "C"); });
		const auto names = [&] {
			std::string text;
			for (const Ref<Chain>& chain : song.GetDevice(rack).GetRack()->chains)
				text += chain->name + " ";
			return text;
		};
		song.Apply([&](Draft& draft) { MoveChain(draft, c, 0); });
		EXPECT_EQ(names(), "C Chain B ");
		song.Apply([&](Draft& draft) { MoveChain(draft, c, 2); });
		EXPECT_EQ(names(), "Chain C B ");
		song.Apply([&](Draft& draft) { RemoveChain(draft, c); });
		EXPECT_EQ(names(), "Chain B ");
	}

	TEST(DeviceEdits, FirstMappingSetsMacro) {
		Racks song;
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		const DeviceID crusher = song.AddDevice(song.FirstChain(rack), "BitCrusher");
		const ParamRef mix = {crusher, 0, "Mix"};
		const ParamRef drive = {crusher, 1, "Drive"};
		song.Apply([&](Draft& draft) {
			MapMacro(draft, rack, 2, mix, 0.0, 1.0, 0.5);
			MapMacro(draft, rack, 2, drive, 0.0, 1.0, 0.9);
		});
		EXPECT_NEAR(*GetParam(*song.project, {rack, 2, ""}), kMacroMaximum * 0.5, 1e-9);
		EXPECT_EQ(song.GetDevice(rack).GetRack()->mappings.size(), 2u);
		song.Apply([&](Draft& draft) { MapMacro(draft, rack, 5, mix, 0.2, 0.4, 0.0); });
		ASSERT_EQ(song.GetDevice(rack).GetRack()->mappings.size(), 2u);
		EXPECT_EQ(song.GetDevice(rack).GetRack()->mappings[1].macro, 5u);
		song.Apply([&](Draft& draft) { SetMappingRange(draft, rack, mix, 1.0, 0.0); });
		EXPECT_EQ(song.GetDevice(rack).GetRack()->mappings[1].minimum, 1.0);
		song.Apply([&](Draft& draft) { UnmapMacro(draft, rack, 2); });
		song.Apply([&](Draft& draft) { Unmap(draft, rack, mix); });
		EXPECT_TRUE(song.GetDevice(rack).GetRack()->mappings.empty());
	}

	TEST(DeviceEdits, MacrosOnlyReachNestedRacks) {
		Racks song;
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		const DeviceID inner = song.AddDevice(song.FirstChain(rack), "Rack");
		const DeviceID deep = song.AddDevice(song.FirstChain(inner), "Limiter");
		const DeviceID outside = song.AddDevice(song.track, "Limiter");
		song.Apply([&](Draft& draft) {
			MapMacro(draft, rack, 0, {deep, limiter::Gain, ""}, 0.0, 24.0, 0.0);
			MapMacro(draft, rack, 1, {song.FirstChain(inner), (ParamKey)MixerParam::Volume, ""}, -60.0, 0.0, 1.0);
			MapMacro(draft, rack, 2, {outside, limiter::Gain, ""}, 0.0, 24.0, 0.0);
		});
		EXPECT_EQ(song.GetDevice(rack).GetRack()->mappings.size(), 2u);
		song.Apply([&](Draft& draft) { MoveDevices(draft, {deep}, song.track, 0); });
		ASSERT_EQ(song.GetDevice(rack).GetRack()->mappings.size(), 1u);
		song.Apply([&](Draft& draft) { RemoveDevices(draft, {inner}); });
		EXPECT_TRUE(song.GetDevice(rack).GetRack()->mappings.empty());
	}

	TEST(DeviceEdits, ModulatorsCantTargetTempoOrThemselves) {
		Racks song;
		const DeviceID modulator = song.AddDevice(song.track, "Modulator");
		const DeviceID limiter = song.AddDevice(song.other, "Limiter");
		const ParamRef gain = {limiter, limiter::Gain, "Gain"};
		const ParamRef volume = {song.other, (ParamKey)MixerParam::Volume, "Volume"};
		song.Apply([&](Draft& draft) {
			AddTarget(draft, modulator, gain, 0.0, 6.0);
			AddTarget(draft, modulator, gain, 0.0, 12.0);
			AddTarget(draft, modulator, volume, -60.0, 0.0);
			AddTarget(draft, modulator, {modulator, 0, ""}, 0.0, 1.0);
			AddTarget(draft, modulator, {draft.Get().master->id, (ParamKey)MixerParam::BPM, ""}, 60.0, 90.0);
		});
		EXPECT_EQ(song.GetDevice(modulator).GetModulator()->targets.size(), 2u);
		song.Apply([&](Draft& draft) { RemoveDevices(draft, {limiter}); });
		ASSERT_EQ(song.GetDevice(modulator).GetModulator()->targets.size(), 1u);
		song.Apply([&](Draft& draft) { RemoveTarget(draft, modulator, volume); });
		EXPECT_TRUE(song.GetDevice(modulator).GetModulator()->targets.empty());
	}

	TEST(DeviceEdits, RemovedTrackDropsTargets) {
		Racks song;
		const DeviceID modulator = song.AddDevice(song.track, "Modulator");
		const DeviceID limiter = song.AddDevice(song.other, "Limiter");
		song.Apply([&](Draft& draft) { AddTarget(draft, modulator, {limiter, limiter::Gain, "Gain"}, 0.0, 6.0); });
		song.Apply([&](Draft& draft) { RemoveTracks(draft, {song.other}); });
		EXPECT_TRUE(song.GetDevice(modulator).GetModulator()->targets.empty());
	}

	TEST(DeviceEdits, ParametersClampToRange) {
		Racks song;
		const DeviceID limiter = song.AddDevice(song.track, "Limiter");
		song.Apply([&](Draft& draft) { SetParam(draft, {limiter, limiter::Gain, ""}, 1e9); });
		EXPECT_EQ(*GetParam(*song.project, {limiter, limiter::Gain, ""}), FindSpec(*song.project, {limiter, limiter::Gain, ""})->maximum);
		song.Apply([&](Draft& draft) { SetParam(draft, {song.track, (ParamKey)MixerParam::Pan, ""}, -7.0); });
		EXPECT_EQ(song.GetTrack(song.track).mixer.pan, -1.0);
		EXPECT_EQ(FindSpec(*song.project, {song.track, (ParamKey)MixerParam::BPM, ""}), nullptr);
		EXPECT_NE(FindSpec(*song.project, {song.project->master->id, (ParamKey)MixerParam::BPM, ""}), nullptr);
		EXPECT_FALSE(GetParam(*song.project, {limiter, 999, ""}).has_value());
	}

	TEST(DeviceEdits, PluginValuesAreStoredByKey) {
		Racks song;
		PluginRef ref;
		ref.path = "C:/synth.vst3";
		ref.name = "Synth";
		ref.instrument = true;
		const Ref<Device> plugin = MakePluginDevice(ref);
		song.Apply([&](Draft& draft) { InsertDevice(draft, song.track, 0, plugin); });
		EXPECT_FALSE(GetParam(*song.project, {plugin->id, 700, ""}).has_value());
		song.Apply([&](Draft& draft) {
			SetParam(draft, {plugin->id, 700, ""}, 0.25);
			SetParam(draft, {plugin->id, 3, ""}, 4.0);
			SetParam(draft, {plugin->id, 700, ""}, 0.5);
		});
		EXPECT_EQ(*GetParam(*song.project, {plugin->id, 700, ""}), 0.5);
		EXPECT_EQ(*GetParam(*song.project, {plugin->id, 3, ""}), 1.0);
		EXPECT_EQ(song.GetDevice(plugin->id).GetPlugin()->values.size(), 2u);
	}

	TEST(DeviceEdits, CopiesUsePlayOrder) {
		Racks song;
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		const DeviceID inner = song.AddDevice(song.FirstChain(rack), "Phaser");
		const DeviceID limiter = song.AddDevice(song.track, "Limiter");
		const DeviceID elsewhere = song.AddDevice(song.other, "BitCrusher");
		EXPECT_EQ(song.Text(CopyDevices(*song.project, {elsewhere, limiter, inner})), "Phaser Limiter BitCrusher");
		const std::vector<Ref<Device>> copies = CopyDevices(*song.project, {inner, rack});
		EXPECT_EQ(song.Text(copies), "Rack[Phaser]");
		EXPECT_NE(copies[0]->id, rack);
		EXPECT_TRUE(CopyDevices(*song.project, {}).empty());
	}

	TEST(DeviceEdits, CopiesHaveSeparateStateAndLinks) {
		Racks song;
		const DeviceID limiter = song.AddDevice(song.track, "Limiter");
		const DeviceID modulator = song.AddDevice(song.track, "Modulator");
		song.Apply([&](Draft& draft) {
			AddTarget(draft, modulator, {limiter, limiter::Gain, "Gain"}, 0.0, 6.0);
			AddPoint(draft, {limiter, limiter::Gain, "Gain"}, 1.0, 3.0);
		});
		const DeviceIDs copies = song.Apply([&](Draft& draft) { return DuplicateDevices(draft, {limiter, modulator}); });
		EXPECT_EQ(song.Text(), "Limiter Limiter Modulator Modulator");
		EXPECT_EQ(song.GetDevice(copies[1]).GetModulator()->targets[0].param.owner.value, copies[0].value);
		EXPECT_EQ(song.GetDevice(copies[0]).curves.size(), 1u);
		EXPECT_NE(song.GetDevice(copies[0]).curves[0]->points[0].id, song.GetDevice(limiter).curves[0]->points[0].id);
	}

	TEST(DeviceEdits, RackTakesSelectedDevicesAlong) {
		Racks song;
		const DeviceID rack = song.AddDevice(song.track, "Rack");
		const DeviceID inner = song.AddDevice(song.FirstChain(rack), "Limiter");
		song.Apply([&](Draft& draft) { MapMacro(draft, rack, 0, {inner, limiter::Gain, ""}, 0.0, 24.0, 0.0); });
		const DeviceIDs copies = song.Apply([&](Draft& draft) { return DuplicateDevices(draft, {inner, rack}); });
		EXPECT_EQ(song.Text(), "Rack[Limiter] Rack[Limiter]");
		ASSERT_EQ(copies.size(), 1u);
		const Rack& copy = *song.GetDevice(copies[0]).GetRack();
		EXPECT_EQ(copy.mappings.at(0).target.owner.value, copy.chains[0]->devices[0]->id.value);
		EXPECT_TRUE(song.Apply([&](Draft& draft) { return MoveDevices(draft, {inner, rack}, song.other, 0); }));
		EXPECT_EQ(song.Text(song.GetTrack(song.other).devices), "Rack[Limiter]");
		EXPECT_EQ(song.GetDevice(rack).GetRack()->mappings.size(), 1u);
	}

	TEST(DeviceEdits, PastedDevicesLoseDeadTargets) {
		Racks song;
		const DeviceID modulator = song.AddDevice(song.track, "Modulator");
		const DeviceID near = song.AddDevice(song.track, "Limiter");
		const DeviceID gone = song.AddDevice(song.other, "Limiter");
		song.Apply([&](Draft& draft) {
			AddTarget(draft, modulator, {near, limiter::Gain, ""}, 0.0, 6.0);
			AddTarget(draft, modulator, {gone, limiter::Gain, ""}, 0.0, 6.0);
		});
		const std::vector<Ref<Device>> copies = CopyDevices(*song.project, {modulator, near});
		song.Apply([&](Draft& draft) { RemoveDevices(draft, {gone}); });
		const DeviceIDs pasted = song.Apply([&](Draft& draft) { return InsertDevices(draft, song.track, 1, copies); });
		EXPECT_EQ(song.Text(), "Modulator Modulator Limiter Limiter");
		ASSERT_EQ(pasted.size(), 2u);
		const Modulator& copy = *song.GetDevice(pasted[0]).GetModulator();
		ASSERT_EQ(copy.targets.size(), 1u);
		EXPECT_EQ(copy.targets[0].param.owner.value, pasted[1].value);
		EXPECT_EQ(song.Apply([&](Draft& draft) { return InsertDevices(draft, song.track, (usize)-1, CloneDevices(copies)); }).size(), 2u);
		EXPECT_EQ(song.Text(), "Modulator Modulator Limiter Limiter Modulator Limiter");
	}

	TEST(DeviceEdits, NewSidechainPicksKick) {
		Racks song;
		const TrackID kick = song.AddTrack("My Kick 2");
		song.AddTrack("Kick Layer");
		const DeviceID duck = song.AddDevice(song.track, "AutoSidechain");
		const DeviceID own = song.AddDevice(kick, "AutoSidechain");
		song.Apply([&](Draft& draft) {
			GuessSidechainSource(draft, duck);
			GuessSidechainSource(draft, own);
		});
		EXPECT_EQ(song.GetDevice(duck).GetSidechain()->source, kick);
		EXPECT_EQ(song.GetDevice(own).GetSidechain()->sourceName, "Kick Layer");
		song.Apply([&](Draft& draft) {
			SetSidechainSource(draft, duck, song.other);
			GuessSidechainSource(draft, duck);
		});
		EXPECT_EQ(song.GetDevice(duck).GetSidechain()->source, song.other);
	}

	TEST(DeviceEdits, SidechainStoresSourceName) {
		Racks song;
		const DeviceID duck = song.AddDevice(song.track, "AutoSidechain");
		song.Apply([&](Draft& draft) { SetSidechainSource(draft, duck, song.other); });
		EXPECT_EQ(song.GetDevice(duck).GetSidechain()->source, song.other);
		EXPECT_EQ(song.GetDevice(duck).GetSidechain()->sourceName, "Lead");
	}
}
