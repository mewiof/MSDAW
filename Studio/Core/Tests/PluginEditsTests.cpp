#include "SessionRig.h"

namespace daw::test {
	namespace {
		constexpr f64 kClose = 1e-6;
		const std::string kFiles[] = {VST2("TestVST2"), "TestVST3.vst3"};
	}

	HIDDEN_TEST(PluginEdits, KnobGestureIsOneStep) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			const usize step = rig.GetStep();
			rig.Do(device, TestPluginAct::Begin, 1);
			rig.Do(device, TestPluginAct::Edit, 1, 0.6);
			rig.Tick();
			EXPECT_NEAR(rig.GetValue(device, 1), 0.6, kClose);
			rig.Tick(120);
			rig.Do(device, TestPluginAct::Edit, 1, 0.9);
			rig.Tick();
			rig.Do(device, TestPluginAct::End, 1);
			rig.Tick();
			EXPECT_EQ(rig.GetStep(), step + 1);
			EXPECT_EQ(rig.GetDocument().GetHistory().GetUndoLabel(), "Test Effect: Tone");
			EXPECT_EQ(rig.GetDocument().GetDragOwner(), nullptr);

			rig.GetDocument().Undo();
			rig.Tick(2);
			EXPECT_EQ(rig.GetStep(), step);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.5, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.5, kClose);
			rig.GetDocument().Redo();
			rig.Tick(2);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.9, kClose);
		}
	}

	HIDDEN_TEST(PluginEdits, GestureWithoutEndTimesOut) {
		SessionRig rig;
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), VST2("TestVST2"));
		rig.Settle();
		const usize step = rig.GetStep();
		for (const f64 value : {0.6, 0.7, 0.8}) {
			rig.Do(device, TestPluginAct::Edit, 1, value);
			rig.Tick(10);
		}
		EXPECT_EQ(rig.GetStep(), step);
		rig.Tick(60);
		EXPECT_EQ(rig.GetStep(), step + 1);
		rig.Do(device, TestPluginAct::Edit, 1, 0.2);
		rig.Tick(10);
		rig.Do(device, TestPluginAct::Edit, 0, 0.3);
		rig.Tick(60);
		EXPECT_EQ(rig.GetStep(), step + 3);
		rig.GetDocument().Undo();
		EXPECT_NEAR(rig.GetValue(device, 0), 1.0, kClose);
		EXPECT_NEAR(rig.GetValue(device, 1), 0.2, kClose);
		rig.GetDocument().Undo();
		EXPECT_NEAR(rig.GetValue(device, 1), 0.8, kClose);
	}

	HIDDEN_TEST(PluginEdits, SimultaneousKnobsAreOneStep) {
		SessionRig rig;
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), "TestVST3.vst3");
		rig.Settle();
		const usize step = rig.GetStep();
		rig.Do(device, TestPluginAct::Begin, 0);
		rig.Do(device, TestPluginAct::Begin, 1);
		for (const f64 value : {0.4, 0.3}) {
			rig.Do(device, TestPluginAct::Edit, 0, value);
			rig.Do(device, TestPluginAct::Edit, 1, value);
			rig.Tick(5);
		}
		rig.Do(device, TestPluginAct::End, 0);
		rig.Tick(5);
		EXPECT_EQ(rig.GetStep(), step);
		rig.Do(device, TestPluginAct::End, 1);
		rig.Tick();
		EXPECT_EQ(rig.GetStep(), step + 1);
		rig.GetDocument().Undo();
		EXPECT_NEAR(rig.GetValue(device, 0), 1.0, kClose);
		EXPECT_NEAR(rig.GetValue(device, 1), 0.5, kClose);
	}

	HIDDEN_TEST(PluginEdits, PresetOfEditsIsOneStep) {
		for (const std::string& file : kFiles) {
			for (const bool marked : {true, false}) {
				SCOPED_TRACE(file);
				SessionRig rig;
				const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
				rig.Settle();
				const usize step = rig.GetStep();
				for (i32 i = 0; i < 4; ++i) {
					if (marked)
						rig.Do(device, TestPluginAct::Begin, i);
					rig.Do(device, TestPluginAct::Edit, i, 0.125);
					if (marked)
						rig.Do(device, TestPluginAct::End, i);
				}
				rig.Tick(60);
				EXPECT_EQ(rig.GetStep(), step + 1);
				EXPECT_NEAR(rig.GetValue(device, 3), 0.125, kClose);
				rig.GetDocument().Undo();
				rig.Tick(4);
				EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 1.0, kClose);
				EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.5, kClose);
				EXPECT_NEAR(rig.GetPlugin(device).GetValue(2), 0.0, kClose);
			}
		}
	}

	HIDDEN_TEST(PluginEdits, UnchangedValueAddsNoStep) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			rig.session.GetControls().Set(rig.GetParam(device, 1), 0.7);
			rig.Tick(4);
			const usize step = rig.GetStep();
			for (const i32 index : {0, 1}) {
				rig.Do(device, TestPluginAct::Begin, index);
				rig.Do(device, TestPluginAct::Edit, index, rig.GetPlugin(device).GetValue((u32)index));
				rig.Do(device, TestPluginAct::End, index);
				rig.Tick(4);
			}
			EXPECT_EQ(rig.GetStep(), step);
		}
	}

	HIDDEN_TEST(PluginEdits, ClosedWindowEndsGesture) {
		SessionRig rig;
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), VST2("TestVST2"));
		rig.Settle();
		const usize step = rig.GetStep();
		rig.Do(device, TestPluginAct::Begin, 1);
		rig.Do(device, TestPluginAct::Edit, 1, 0.9);
		rig.Tick(90);
		EXPECT_EQ(rig.GetStep(), step);
		rig.session.CloseEditor(device);
		rig.Tick(90);
		EXPECT_EQ(rig.GetStep(), step + 1);
		EXPECT_EQ(rig.GetDocument().GetDragOwner(), nullptr);
	}

	HIDDEN_TEST(PluginEdits, EditsGoOnAfterDeleteAndUndo) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			rig.Apply([&](Draft& draft) { edits::RemoveDevices(draft, {device}); });
			rig.Tick(4);
			rig.GetDocument().Undo();
			rig.Tick(4);
			const usize step = rig.GetStep();
			rig.Do(device, TestPluginAct::Begin, 1);
			rig.Do(device, TestPluginAct::Edit, 1, 0.9);
			rig.Do(device, TestPluginAct::End, 1);
			rig.Tick(4);
			EXPECT_EQ(rig.GetStep(), step + 1);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.9, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.9, kClose);
			rig.session.GetControls().Set(rig.GetParam(device, 0), 0.25);
			rig.Tick(4);
			rig.GetDocument().Undo();
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 1.0, kClose);
		}
	}

	TEST(PluginEdits, UndoOfRoundedValues) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			rig.Let(device, TestPluginAct::Round, 1, 4.0);
			const ParamRef tone = rig.GetParam(device, 1);
			rig.session.GetControls().Set(tone, 0.75);
			rig.Tick(10);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.75, kClose);
			rig.session.GetControls().Set(tone, 0.3);
			rig.Tick(10);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.25, kClose);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.3, kClose);
			rig.GetDocument().Undo();
			rig.Tick(10);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.75, kClose);
			rig.GetDocument().Undo();
			rig.Tick(10);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.5, kClose);
		}
	}

	TEST(PluginEdits, PresetReplacesRoundedValue) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			rig.Let(device, TestPluginAct::Round, 1, 4.0);
			rig.session.GetControls().Set(rig.GetParam(device, 1), 0.3);
			rig.Tick(10);
			rig.Let(device, TestPluginAct::Drift, 1, 0.75);
			rig.Tick(10);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.75, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.75, kClose);
		}
	}

	TEST(PluginEdits, UndoRestoresDrivenKnobs) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID rack = rig.AddDevice(rig.AddTrack(), "Rack");
			const DeviceID device = rig.AddPlugin(find::DeviceByID(rig.Get(), rack).device->GetRack()->chains[0]->id, file);
			rig.Settle();
			rig.Apply([&](Draft& draft) {
				edits::MapMacro(draft, rack, 0, rig.GetParam(device, 0), 0.0, 1.0, 0.25);
				edits::AddPoint(draft, rig.GetParam(device, 1), 0.0, 0.9);
			});
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 0.25, 0.01);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.9, kClose);
			EXPECT_NEAR(rig.GetValue(device, 0), 1.0, kClose);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.5, kClose);
			rig.GetDocument().Undo();
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 1.0, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.5, kClose);
		}
	}

	TEST(PluginEdits, HistoryJumpsRestoreKnobs) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const TrackID track = rig.AddTrack();
			const DeviceID device = rig.AddPlugin(track, file);
			rig.Settle();
			const usize step = rig.GetStep();
			rig.Apply([&](Draft& draft) { draft.EditTrack(track)->name = "Renamed"; });
			rig.Tick(4);
			rig.Let(device, TestPluginAct::Drift, 1, 0.25);
			rig.session.GetControls().Set(rig.GetParam(device, 1), 0.9);
			rig.Tick(4);
			rig.GetDocument().JumpTo(step);
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.25, kClose);
		}
	}

	TEST(PluginEdits, OtherStatesKeepTheirValues) {
		SessionRig rig;
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), VST2("TestVST2"));
		rig.Settle();
		auto state = std::make_shared<PluginState>();
		const f32 values[4] = {0.25f, 0.25f, 0.25f, 0.25f};
		state->data.assign((const u8*)values, (const u8*)values + sizeof(values));
		rig.Apply([&](Draft& draft) { draft.EditDevice(device)->GetPlugin()->state = std::make_shared<PluginStateCell>(PluginStateCell{state}); });
		rig.Tick(4);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.25, kClose);
		rig.session.GetControls().Set(rig.GetParam(device, 1), 0.9);
		rig.Tick(4);
		rig.GetDocument().Undo();
		rig.Tick(4);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.25, kClose);
		rig.GetDocument().Undo();
		rig.Tick(4);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.5, kClose);
	}

	HIDDEN_TEST(PluginEdits, PresetAddsNoStep) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const TrackID track = rig.AddTrack();
			const DeviceID device = rig.AddPlugin(track, file);
			rig.Settle();
			rig.Do(device, TestPluginAct::Begin, 1);
			rig.Do(device, TestPluginAct::Edit, 1, 0.9);
			rig.Do(device, TestPluginAct::End, 1);
			rig.Tick(4);
			ASSERT_TRUE(rig.GetDocument().Save(rig.folder / "Song.msdaw"));
			EXPECT_FALSE(rig.GetDocument().IsModified());

			const usize step = rig.GetStep();
			rig.Do(device, TestPluginAct::LoadPreset, 0, 0.25);
			rig.Tick(4);
			EXPECT_EQ(rig.GetStep(), step);
			EXPECT_TRUE(rig.GetDocument().IsModified());
			EXPECT_NEAR(rig.GetValue(device, 1), 0.25, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.25, kClose);
			rig.GetDocument().Undo();
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.25, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 0.25, kClose);
		}
	}

	TEST(PluginEdits, DetectsUnreportedChanges) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			rig.session.GetControls().Set(rig.GetParam(device, 1), 0.7);
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.7, kClose);
			const usize step = rig.GetStep();
			rig.Let(device, TestPluginAct::Drift, 1, 0.3);
			rig.Tick(10);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.3, kClose);
			EXPECT_EQ(rig.GetStep(), step);
			rig.session.GetControls().Set(rig.GetParam(device, 0), 0.5);
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.3, kClose);

			rig.Let(device, TestPluginAct::Drift, 1, 0.4);
			ASSERT_TRUE(rig.session.Save(rig.folder / "Song.msdaw"));
			ProjectFile saved;
			ASSERT_TRUE(LoadProject(rig.folder / "Song.msdaw", saved));
			const ParamKey tone = rig.GetParam(device, 1).key;
			EXPECT_NEAR(edits::GetParam(*saved.project, {SessionRig::FindPlugin(*saved.project), tone, {}}).value_or(-1.0), 0.4, kClose);
		}
	}

	TEST(PluginEdits, PendingEditSurvives) {
		SessionRig rig;
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), VST2("TestVST2"));
		rig.Settle();
		rig.session.GetControls().Set(rig.GetParam(device, 1), 0.7);
		rig.Tick(4);
		rig.session.GetControls().Set(rig.GetParam(device, 1), 0.2);
		for (u32 i = 0; i < 20; ++i)
			rig.session.Update(rig.seconds += 0.01);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.7, kClose);
		ASSERT_TRUE(rig.session.Save(rig.folder / "Song.msdaw"));
		EXPECT_NEAR(rig.GetValue(device, 1), 0.2, kClose);
		rig.Tick(4);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.2, kClose);
		EXPECT_NEAR(rig.GetValue(device, 1), 0.2, kClose);
	}

	HIDDEN_TEST(PluginEdits, DrivenKnobSnapsBack) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID rack = rig.AddDevice(rig.AddTrack(), "Rack");
			const DeviceID device = rig.AddPlugin(find::DeviceByID(rig.Get(), rack).device->GetRack()->chains[0]->id, file);
			rig.Settle();
			const ParamRef tone = rig.GetParam(device, 1);
			rig.Apply([&](Draft& draft) { edits::MapMacro(draft, rack, 0, tone, 0.0, 1.0, 0.5); });
			rig.Tick(4);
			const f64 driven = rig.session.GetControls().GetLive(tone);
			EXPECT_NEAR(driven, 0.5, 0.01);
			EXPECT_EQ(rig.session.GetControls().GetDriver(tone), ParamDriver::Macro);
			const Ref<Project> before = rig.GetDocument().GetRef();
			rig.Do(device, TestPluginAct::Begin, 1);
			rig.Do(device, TestPluginAct::Edit, 1, 0.9);
			rig.Do(device, TestPluginAct::End, 1);
			rig.Tick(4);
			EXPECT_EQ(rig.GetDocument().GetRef(), before);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), driven, kClose);
			EXPECT_FALSE(rig.session.GetControls().Set(tone, 0.1));
			EXPECT_EQ(rig.GetDocument().GetRef(), before);
		}
	}

	HIDDEN_TEST(PluginEdits, PresetsDontMoveDrivenKnobs) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			rig.Apply([&](Draft& draft) { edits::AddPoint(draft, rig.GetParam(device, 1), 0.0, 0.75); });
			rig.Tick(4);
			rig.Do(device, TestPluginAct::LoadPreset, 0, 0.25);
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 0.25, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.75, kClose);
			const PluginExports exports(rig.GetPlugin(device).GetRef());
			const i32 told = exports.log->valueCount;
			rig.Let(device, TestPluginAct::Drift, 1, 0.1);
			rig.Tick(6);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.75, kClose);
			EXPECT_EQ(exports.log->valueCount, told + 1);
		}
	}

	HIDDEN_TEST(PluginEdits, TouchOverridesAutomationUntilStart) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			const ParamRef tone = rig.GetParam(device, 1);
			rig.Apply([&](Draft& draft) { edits::AddPoint(draft, tone, 0.0, 0.75); });
			rig.Tick(4);
			EXPECT_EQ(rig.session.GetControls().GetDriver(tone), ParamDriver::Automation);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.75, kClose);
			rig.Do(device, TestPluginAct::Begin, 1);
			rig.Do(device, TestPluginAct::Edit, 1, 0.1);
			rig.Tick(4);
			rig.Do(device, TestPluginAct::End, 1);
			rig.Tick(4);
			EXPECT_TRUE(rig.session.GetEngine().IsOverridden(tone));
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.1, kClose);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.1, kClose);
			rig.session.Play();
			rig.Tick(4);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.75, kClose);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.1, kClose);
		}
	}

	HIDDEN_TEST(PluginEdits, WaitsDuringOtherDrags) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID device = rig.AddPlugin(track, VST2("TestVST2"));
		rig.Settle();
		const usize step = rig.GetStep();
		const i32 owner = 0;
		const auto drag = [&](f64 volume) {
			rig.session.GetControls().Drag(&owner, {track, (ParamKey)MixerParam::Volume, {}}, volume);
			rig.Tick();
		};
		drag(-3.0);
		rig.Do(device, TestPluginAct::Edit, 1, 0.9);
		drag(-6.0);
		drag(-9.0);
		EXPECT_EQ(rig.GetDocument().GetDragOwner(), &owner);
		EXPECT_LT(rig.GetValue(device, 1), 0.0);
		rig.GetDocument().EndDrag();
		rig.Tick(60);
		EXPECT_NEAR(rig.GetValue(device, 1), 0.9, kClose);
		EXPECT_EQ(rig.GetStep(), step + 2);
		EXPECT_EQ(find::TrackByID(rig.Get(), track)->mixer.volumeDb, -9.0);
		rig.GetDocument().Undo();
		rig.Tick(4);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.5, kClose);
	}

	HIDDEN_TEST(PluginEdits, LearnAddsTouchedKnobs) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID device = rig.AddPlugin(track, "TestVST3.vst3");
		const DeviceID other = rig.AddPlugin(track, VST2("Synth"));
		rig.Settle();
		rig.session.GetPluginEdits().SetLearning(device);
		rig.Do(device, TestPluginAct::Edit, 2, 0.5);
		rig.Tick();
		rig.Do(device, TestPluginAct::Edit, 0, 0.5);
		rig.Tick(60);
		rig.Do(other, TestPluginAct::Edit, 1, 0.1);
		rig.Tick(60);
		EXPECT_EQ(rig.GetStored(device).panel, (std::vector<ParamKey>{1002, 1000}));
		EXPECT_TRUE(rig.GetStored(other).panel.empty());
		EXPECT_EQ(rig.session.GetControls().GetLastEdited(), rig.GetParam(other, 1));
		rig.GetDocument().Undo();
		rig.GetDocument().Undo();
		EXPECT_EQ(rig.GetStored(device).panel, (std::vector<ParamKey>{1002}));
	}

	HIDDEN_TEST(PluginEdits, KnobMovedAgainIsLastEdited) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID device = rig.AddPlugin(track, VST2("TestVST2"));
		rig.Settle();
		const ParamRef volume = {track, (ParamKey)MixerParam::Volume, {}};
		for (const f64 value : {0.6, 0.7}) {
			rig.Do(device, TestPluginAct::Edit, 1, value);
			rig.Tick(4);
			EXPECT_EQ(rig.session.GetControls().GetLastEdited(), rig.GetParam(device, 1));
			rig.session.GetControls().Set(volume, -6.0);
			rig.Tick(4);
			EXPECT_EQ(rig.session.GetControls().GetLastEdited(), volume);
		}
	}

	HIDDEN_TEST(PluginEdits, IgnoresUnusableParameters) {
		SessionRig rig;
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), "TestVST3.vst3");
		rig.Settle();
		ASSERT_TRUE(rig.session.Save(rig.folder / "Song.msdaw"));
		const Ref<Project> before = rig.GetDocument().GetRef();
		rig.Do(device, TestPluginAct::Edit, 4, 0.5);
		rig.Tick(4);
		EXPECT_EQ(rig.GetDocument().GetRef(), before);
		EXPECT_TRUE(rig.GetDocument().IsModified());
		ASSERT_TRUE(rig.session.Save(rig.folder / "Song.msdaw"));
		rig.Do(device, TestPluginAct::Touch);
		rig.session.CloseEditor(device);
		rig.Tick();
		EXPECT_TRUE(rig.GetDocument().IsModified());
	}

	TEST(PluginEdits, ChangesWithoutWindowArentEdits) {
		for (const std::string& file : kFiles) {
			SCOPED_TRACE(file);
			SessionRig rig;
			const DeviceID device = rig.AddPlugin(rig.AddTrack(), file);
			rig.Settle();
			rig.session.GetControls().Set(rig.GetParam(device, 1), 0.7);
			rig.Tick(4);
			ASSERT_TRUE(rig.session.Save(rig.folder / "Song.msdaw"));
			const usize step = rig.GetStep();
			rig.Let(device, TestPluginAct::Touch);
			if (rig.GetPlugin(device).GetParamCount() > 4)
				rig.Let(device, TestPluginAct::Edit, 4, 0.5);
			rig.Let(device, TestPluginAct::Edit, 0, 0.6);
			rig.Let(device, TestPluginAct::Edit, 1, 0.4);
			rig.Tick(60);
			EXPECT_EQ(rig.GetStep(), step);
			EXPECT_FALSE(rig.GetDocument().IsModified());
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 0.6, kClose);
			EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.4, kClose);
			EXPECT_NEAR(rig.GetValue(device, 1), 0.4, kClose);
			EXPECT_LT(rig.GetValue(device, 0), 0.0);

			rig.Let(device, TestPluginAct::LoadPreset, 0, 0.25);
			rig.Tick(60);
			EXPECT_FALSE(rig.GetDocument().IsModified());
			EXPECT_NEAR(rig.GetValue(device, 1), 0.25, kClose);
		}
	}

	TEST(PluginEdits, ResolvesLegacyNamesOnLoad) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		auto old = std::make_shared<Device>(*MakePluginDevice(MakeRef("TestVST3.vst3")));
		old->GetPlugin()->legacyPanel = {2, 0};
		old->GetPlugin()->legacyValues = {{0, 0.25}};
		const DeviceID device = rig.Add(track, old);
		auto curve = std::make_shared<Curve>();
		curve->name = "Tone";
		curve->points = {MakePoint(0.0, 0.8)};
		rig.Apply([&](Draft& draft) { draft.EditTrack(track)->unresolved.push_back(curve); });
		const usize step = rig.GetStep();
		rig.Settle();
		EXPECT_EQ(rig.GetStep(), step);
		EXPECT_EQ(rig.GetStored(device).panel, (std::vector<ParamKey>{1002, 1000}));
		EXPECT_NEAR(rig.GetValue(device, 0), 0.25, kClose);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(0), 0.25, kClose);
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.8, kClose);
		EXPECT_TRUE(find::TrackByID(rig.Get(), track)->unresolved.empty());
	}

	TEST(PluginEdits, ResolvesOldVersions) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const TrackID other = rig.AddTrack();
		const DeviceID device = rig.AddPlugin(track, VST2("TestVST2"));
		auto curve = std::make_shared<Curve>();
		curve->name = "Tone";
		curve->points = {MakePoint(0.0, 0.8)};
		rig.Apply([&](Draft& draft) { draft.EditTrack(track)->unresolved.push_back(curve); });
		rig.Apply([&](Draft& draft) { edits::MoveDevices(draft, {device}, other, 0); });
		rig.Settle();
		rig.GetDocument().Undo();
		rig.Tick(4);
		EXPECT_TRUE(find::TrackByID(rig.Get(), track)->unresolved.empty());
		EXPECT_NEAR(rig.GetPlugin(device).GetValue(1), 0.8, kClose);
	}

	HIDDEN_TEST(PluginEdits, EditBeforeNewParameterList) {
		SessionRig rig;
		const DeviceID device = rig.AddPlugin(rig.AddTrack(), "TestVST3.vst3");
		rig.Settle();
		const ParamRef tone = rig.GetParam(device, 1);
		rig.Do(device, TestPluginAct::Edit, 1, 0.9);
		rig.Do(device, TestPluginAct::Shuffle);
		rig.Tick(60);
		EXPECT_NEAR(edits::GetParam(rig.Get(), tone).value_or(-1.0), 0.9, kClose);
		rig.GetDocument().Undo();
		rig.Tick(4);
		EXPECT_NEAR(rig.session.GetControls().GetValue(tone), 0.5, kClose);
	}

	TEST(PluginEdits, NotePluginFeedsNextPlugin) {
		SessionRig rig;
		const TrackID track = rig.AddTrack();
		const DeviceID notes = rig.AddPlugin(track, VST2("Notes"));
		const DeviceID synth = rig.AddPlugin(track, VST2("Synth"));
		rig.Settle();
		EXPECT_TRUE(rig.GetStored(notes).makesNotes);
		EXPECT_FALSE(rig.GetStored(synth).makesNotes);
		EXPECT_EQ(rig.GetStored(notes).ref.name, "Test Effect");
		const PluginExports exports(rig.GetPlugin(synth).GetRef());
		const i32 seen = exports.log->eventCount;
		rig.session.GetEngine().NoteOn(track, 60, 100);
		rig.Tick(4);
		ASSERT_EQ(exports.log->eventCount, seen + 1);
		EXPECT_EQ(exports.log->events[seen].data1, 72);
		EXPECT_GT(rig.peak, 0.0);
	}
}
