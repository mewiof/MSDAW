#include "Stage.h"

namespace daw::test {
	namespace {
		struct Desk : Stage {
			TrackID track = song.AddTrack("A");
			ParamRef volume = {track, (ParamKey)MixerParam::Volume, "Volume"};
			ParamRef pan = {track, (ParamKey)MixerParam::Pan, "Pan"};

			Desk() {
				SetSample(MakeSignal(960000, [](usize) { return 0.5; }));
				song.AddAudio(track, 0.0, 0.0, 20.0, 20.0);
			}

			void Draw(const ParamRef& param, const std::vector<std::pair<f64, f64>>& points) {
				song.Apply([&](Draft& draft) {
					for (const auto& [beat, value] : points)
						edits::AddPoint(draft, param, beat, value);
				});
			}
			f64 GetLive(const ParamRef& param) {
				const ControlRuntime* control = compiler.FindControl(param);
				return control ? control->live.load() : NAN;
			}
		};
	}

	TEST(Control, FollowsVolumeCurve) {
		Desk stage;
		stage.Draw(stage.volume, {{0.0, 0.0}, {4.0, -40.0}});
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(4 * kBeat);
		for (usize i = 256; i < 4 * kBeat; i += 1000) {
			const f64 wanted = 0.5 * dsp::DbToGain(-40.0 * (f64)i / (4.0 * kBeat));
			ASSERT_NEAR(out.left[i] / wanted, 1.0, 0.003) << i;
		}
	}

	TEST(Control, CurveJumpDoesntClick) {
		Desk stage;
		stage.Draw(stage.pan, {{1.0, -1.0}, {1.001, 1.0}});
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(2 * kBeat);
		EXPECT_EQ(out.right[kBeat - 100], 0.0f);
		EXPECT_EQ(out.left[kBeat + 100], 0.0f);
		for (usize i = 1; i < out.GetFrames(); ++i)
			ASSERT_LT(std::abs(out.left[i] - out.left[i - 1]), 0.02f) << i;
	}

	TEST(Control, CurvesApplyWhileStopped) {
		Desk stage;
		stage.SetParam(stage.track, (ParamKey)MixerParam::Pan, 0.5);
		stage.Draw(stage.pan, {{0.0, -1.0}, {4.0, 1.0}});
		stage.Update();
		stage.Seek(1.0);
		stage.Render(256);
		EXPECT_NEAR(stage.GetLive(stage.pan), -0.5, 1e-9);
		EXPECT_EQ(stage.song.GetTrack(stage.track).mixer.pan, 0.5);
	}

	TEST(Control, OverriddenCurveUsesKnob) {
		Desk stage;
		stage.SetParam(stage.track, (ParamKey)MixerParam::Pan, 1.0);
		stage.Draw(stage.pan, {{0.0, -1.0}});
		stage.options.overridden.insert(stage.pan);
		stage.Update();
		stage.Play();
		EXPECT_EQ(stage.Render(256).left.back(), 0.0f);
		EXPECT_TRUE(std::isnan(stage.GetLive(stage.pan)));
		stage.options.overridden.clear();
		stage.Update();
		EXPECT_EQ(stage.Render(512).right.back(), 0.0f);
	}

	TEST(Control, PluginAutomationIncludesLatency) {
		Desk stage;
		stage.AddPlugin(stage.track, "Gain", 1234);
		const DeviceID late = stage.AddPlugin(stage.track, "Gain");
		const ParamRef cutoff = {late, 3, "Cutoff"};
		stage.Draw(cutoff, {{1.0, 0.25}, {1.001, 0.75}});
		stage.Update();
		stage.Play();
		stage.Render(2 * kBeat);
		const TestPlugin& plugin = stage.Get(late);
		ASSERT_GE(plugin.changes.size(), 2u);
		EXPECT_EQ(plugin.changes.front().value, 0.25);
		EXPECT_EQ(plugin.changes.back().value, 0.75);
		const u64 start = plugin.positions.back().clock - (u64)plugin.positions.back().frame;
		EXPECT_NEAR((f64)(plugin.changes.back().clock - start), 1.001 * kBeat, 32.0);
	}

	TEST(Control, AutomationFollowsLongLatency) {
		Desk stage;
		stage.AddPlugin(stage.track, "Gain", 66560);
		stage.Draw(stage.volume, {{4.0, 0.0}, {4.001, kMinVolumeDb}});
		stage.Update();
		stage.Play();
		const Stereo out = stage.Render(66560 + 5 * kBeat);
		EXPECT_EQ(out.left[66560 + 4 * kBeat - 64], 0.5f);
		EXPECT_EQ(out.left[66560 + 4 * kBeat + 128], 0.0f);
	}

	TEST(Control, PluginsOnlyGetChangedValues) {
		Desk stage;
		const DeviceID device = stage.AddPlugin(stage.track, "Gain");
		stage.SetParam(device, 2, 0.5);
		stage.Update();
		stage.Render(1024);
		EXPECT_EQ(stage.Get(device).changes.size(), 0u);
		stage.SetParam(device, 2, 0.75);
		stage.Update();
		stage.Render(1024);
		stage.Update();
		stage.Render(1024);
		ASSERT_EQ(stage.Get(device).changes.size(), 1u);
		EXPECT_EQ(stage.Get(device).changes[0].value, 0.75);
		stage.compiler.FindDevice(device)->applied.Set(2, 0.125);
		stage.SetParam(device, 2, 0.125);
		stage.Update();
		stage.Render(1024);
		EXPECT_EQ(stage.Get(device).changes.size(), 1u);
	}

	TEST(Control, RemovedCurveRestoresKnob) {
		Desk stage;
		const DeviceID device = stage.AddPlugin(stage.track, "Gain");
		const ParamRef param = {device, 0, "Gain"};
		stage.SetParam(device, 0, 1.0);
		stage.Draw(param, {{0.0, 0.5}});
		stage.Update();
		stage.Play();
		EXPECT_EQ(stage.Render(512).left.back(), 0.25f);
		stage.song.Apply([&](Draft& draft) { edits::ClearCurve(draft, param); });
		stage.Update();
		EXPECT_EQ(stage.Render(512).left.back(), 0.5f);
	}

	TEST(Control, LatencyParametersCantBeAutomated) {
		Desk stage;
		const DeviceID eq = stage.song.AddDevice(stage.track, "EQEight");
		const ParamRef oversample = {eq, eqeight::Oversample, "Oversample"};
		stage.Draw(oversample, {{0.0, 1.0}});
		stage.Update();
		EXPECT_EQ(stage.compiler.FindControl(oversample), nullptr);
	}

	TEST(Control, MacroMovesTargets) {
		Desk stage;
		const DeviceID rack = stage.song.AddDevice(stage.track, "Rack");
		const ChainID chain = stage.song.GetDevice(rack).GetRack()->chains[0]->id;
		const DeviceID gain = stage.AddPlugin(chain, "Gain");
		stage.song.Apply([&](Draft& draft) {
			edits::MapMacro(draft, rack, 2, {gain, 0, "Gain"}, 0.2, 0.6, 0.5);
			edits::MapMacro(draft, rack, 2, {chain, (ParamKey)MixerParam::Pan, "Pan"}, 1.0, -1.0, 0.5);
		});
		stage.SetParam(rack, rack::MacroParam(2), 127.0);
		stage.Update();
		stage.Play();
		Stereo out = stage.Render(512);
		EXPECT_NEAR(out.left.back(), 0.3, 1e-6);
		EXPECT_EQ(out.right.back(), 0.0f);
		stage.SetParam(rack, rack::MacroParam(2), 0.0);
		stage.Update();
		out = stage.Render(512);
		EXPECT_EQ(out.left.back(), 0.0f);
		EXPECT_NEAR(out.right.back(), 0.1, 1e-6);
		stage.Draw({rack, rack::MacroParam(2), "Macro 3"}, {{0.0, 63.5}});
		stage.Draw({gain, 0, "Gain"}, {{0.0, 1.0}});
		stage.Update();
		out = stage.Render(512);
		EXPECT_NEAR(out.left.back(), 0.2, 1e-6);
		stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {rack}, false); });
		stage.Update();
		stage.Render(512);
		EXPECT_EQ(stage.GetLive({gain, 0, "Gain"}), 1.0);
	}

	TEST(Control, MacrosReachNestedRacks) {
		Desk stage;
		const DeviceID outer = stage.song.AddDevice(stage.track, "Rack");
		const DeviceID inner = stage.song.AddDevice(stage.song.GetDevice(outer).GetRack()->chains[0]->id, "Rack");
		const DeviceID gain = stage.AddPlugin(stage.song.GetDevice(inner).GetRack()->chains[0]->id, "Gain");
		stage.song.Apply([&](Draft& draft) {
			edits::MapMacro(draft, inner, 0, {gain, 0, "Gain"}, 0.0, 1.0, 0.0);
			edits::MapMacro(draft, outer, 5, {inner, rack::MacroParam(0), "Macro 1"}, 0.0, 127.0, 0.0);
		});
		stage.SetParam(outer, rack::MacroParam(5), 63.5);
		stage.Update();
		stage.Play();
		EXPECT_NEAR(stage.Render(512).left.back(), 0.25, 1e-6);
	}

	TEST(Control, ModulatorFollowsSong) {
		Desk stage;
		const DeviceID modulator = stage.song.AddDevice(stage.track, "Modulator");
		stage.SetParam(modulator, modulator::ShapeA, modulator::SawUp);
		stage.SetParam(modulator, modulator::XFade, 0.0);
		stage.SetParam(modulator, modulator::Division, 5.0);
		stage.song.Apply([&](Draft& draft) { edits::AddTarget(draft, modulator, stage.pan, -1.0, 1.0); });
		stage.Update();
		stage.Play();
		stage.Render(kBeat / 4);
		const f64 first = stage.GetLive(stage.pan);
		stage.Render(kBeat / 2);
		const f64 second = stage.GetLive(stage.pan);
		EXPECT_LT(first, -0.3);
		EXPECT_GT(second, 0.3);
		stage.Render(kBeat / 2);
		EXPECT_LT(stage.GetLive(stage.pan), 0.0);
		EXPECT_EQ(stage.song.GetTrack(stage.track).mixer.pan, 0.0);
		stage.Draw(stage.pan, {{0.0, 1.0}});
		stage.Update();
		stage.Render(256);
		EXPECT_LT(stage.GetLive(stage.pan), 0.9);
		stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {modulator}, false); });
		stage.Update();
		stage.Render(256);
		EXPECT_EQ(stage.GetLive(stage.pan), 1.0);
	}

	TEST(Control, ModulatorRestartsOnNotes) {
		Desk stage;
		const TrackID lead = stage.song.AddTrack("Lead");
		const DeviceID rack = stage.song.AddDevice(lead, "Rack");
		const DeviceID modulator = stage.song.AddDevice(stage.song.GetDevice(rack).GetRack()->chains[0]->id, "Modulator");
		stage.SetParam(modulator, modulator::ShapeA, modulator::SawUp);
		stage.SetParam(modulator, modulator::XFade, 0.0);
		stage.SetParam(modulator, modulator::Division, 3.0);
		stage.SetParam(modulator, modulator::Restart, 1.0);
		stage.song.Apply([&](Draft& draft) { edits::AddTarget(draft, modulator, stage.pan, 0.0, 1.0); });
		stage.song.AddMIDI(lead, 0.0, 8.0, {MakeNote(1.2503, 0.5)});
		stage.AddPlugin(stage.track, "Gain");
		stage.Update();
		stage.Play();
		stage.Render(29952);
		const f64 before = stage.GetLive(stage.pan);
		stage.Render(256);
		const f64 after = stage.GetLive(stage.pan);
		EXPECT_GT(before, 0.25);
		EXPECT_LT(after, 0.01);
	}

	TEST(Control, ModulatorDrivesMacrosAndModulators) {
		Desk stage;
		const DeviceID rack = stage.song.AddDevice(stage.track, "Rack");
		const DeviceID gain = stage.AddPlugin(stage.song.GetDevice(rack).GetRack()->chains[0]->id, "Gain");
		const DeviceID first = stage.song.AddDevice(stage.track, "Modulator");
		const DeviceID second = stage.song.AddDevice(stage.track, "Modulator");
		for (const DeviceID modulator : {first, second}) {
			stage.SetParam(modulator, modulator::ShapeA, modulator::Square);
			stage.SetParam(modulator, modulator::XFade, 0.0);
			stage.SetParam(modulator, modulator::Division, 0.0);
			stage.SetParam(modulator, modulator::Glide, 0.0);
		}
		stage.song.Apply([&](Draft& draft) {
			edits::MapMacro(draft, rack, 0, {gain, 0, "Gain"}, 0.0, 1.0, 0.0);
			edits::AddTarget(draft, first, {rack, rack::MacroParam(0), "Macro 1"}, 0.0, 127.0);
			edits::AddTarget(draft, second, {first, modulator::Depth, "Depth"}, 0.0, 0.0);
		});
		stage.Update();
		stage.Play();
		stage.Render(1024);
		const f64 turnedDown = stage.GetLive({gain, 0, "Gain"});
		stage.song.Apply([&](Draft& draft) { edits::SetDevicesEnabled(draft, {second}, false); });
		stage.Update();
		stage.Render(1024);
		EXPECT_NEAR(stage.GetLive({gain, 0, "Gain"}), 1.0, 1e-6);
		EXPECT_LT(turnedDown, 0.999);
	}

	TEST(Control, ControlCyclesDontHang) {
		Desk stage;
		const DeviceID first = stage.song.AddDevice(stage.track, "Modulator");
		const DeviceID second = stage.song.AddDevice(stage.track, "Modulator");
		stage.song.Apply([&](Draft& draft) {
			edits::AddTarget(draft, first, {second, modulator::Rate, "Rate"}, 0.1, 2.0);
			edits::AddTarget(draft, second, {first, modulator::Rate, "Rate"}, 0.1, 2.0);
		});
		stage.Update();
		stage.Play();
		stage.Render(kBeat);
		EXPECT_TRUE(std::isfinite(stage.GetLive({first, modulator::Rate, "Rate"})));
	}
}
