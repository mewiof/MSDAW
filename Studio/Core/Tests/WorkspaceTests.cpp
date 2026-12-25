#include "Build.h"
#include "Edit/CurveEdits.h"
#include "Edit/DeviceEdits.h"
#include "Edit/NoteEdits.h"
#include "Edit/TrackEdits.h"
#include "Screen/Commands.h"
#include "Screen/Workspace.h"

#include <gtest/gtest.h>

#include <set>

namespace daw::test {
	namespace {
		struct WorkspaceTest : ::testing::Test {
			Document document;
			Workspace workspace;
			TrackID a, b, c;

			WorkspaceTest() {
				document.Apply("Test", [&](Draft& draft) {
					a = edits::AddTrack(draft, {}, "A");
					b = edits::AddTrack(draft, {}, "B");
					c = edits::AddTrack(draft, {}, "C");
				});
				workspace.Update(document);
			}
			void Remove(TrackID track) {
				document.Apply("Remove", [&](Draft& draft) { edits::RemoveTracks(draft, {track}); });
				workspace.Update(document);
			}
		};
	}

	TEST_F(WorkspaceTest, OpenSelectsFirstTrack) {
		EXPECT_EQ(workspace.tracks.Get(), std::vector{a});
		workspace.SelectTrack(c);
		workspace.area = Area::Devices;
		document.New();
		workspace.Update(document);
		EXPECT_EQ(workspace.GetTrack(document.Get()), document.Get().master->id);
		EXPECT_EQ(workspace.area, Area::Arrangement);
	}

	TEST_F(WorkspaceTest, KeysGoToShownArea) {
		using Panel = Workspace::Panel;
		const auto leave = [&](Area from, Panel panel, bool library, bool panelOpen, bool expanded) {
			workspace.area = from;
			workspace.panel = panel;
			workspace.LeaveHiddenArea(library, panelOpen, expanded);
			return workspace.area;
		};
		for (const Area area : {Area::Arrangement, Area::Automation, Area::Tracks, Area::Library, Area::Notes}) {
			EXPECT_EQ(leave(area, Panel::Clip, true, true, false), area);
			EXPECT_EQ(leave(area, Panel::Clip, true, true, true), Area::Notes);
		}
		EXPECT_EQ(leave(Area::Library, Panel::Clip, false, true, false), Area::Arrangement);
		EXPECT_EQ(leave(Area::Notes, Panel::Devices, true, true, false), Area::Arrangement);
		EXPECT_EQ(leave(Area::Notes, Panel::Clip, true, false, false), Area::Arrangement);
		EXPECT_EQ(leave(Area::Devices, Panel::Devices, true, true, false), Area::Devices);
		EXPECT_EQ(leave(Area::Devices, Panel::Clip, true, true, false), Area::Arrangement);
		EXPECT_EQ(leave(Area::Devices, Panel::Devices, true, false, false), Area::Arrangement);
	}

	TEST_F(WorkspaceTest, DeletedTrackSelectsNext) {
		workspace.SelectTrack(b);
		Remove(b);
		EXPECT_EQ(workspace.tracks.GetFocus(), c);
		Remove(c);
		EXPECT_EQ(workspace.tracks.GetFocus(), a);
		Remove(a);
		EXPECT_EQ(workspace.tracks.GetFocus(), document.Get().master->id);
		document.Undo();
		workspace.Update(document);
		EXPECT_EQ(workspace.tracks.GetFocus(), document.Get().master->id);
	}

	TEST_F(WorkspaceTest, DeletedTrackSelectsShownGroup) {
		const TrackID group = document.Apply("Group", [&](Draft& draft) { return edits::GroupTracks(draft, {a, b}); });
		document.view.tracks[group].folded = true;
		workspace.SelectTrack(c);
		workspace.Update(document);
		Remove(c);
		EXPECT_EQ(workspace.tracks.GetFocus(), group);
	}

	TEST_F(WorkspaceTest, NewDeviceGoesAfterFocused) {
		const Ref<Device> eq = MakeDevice("EQEight");
		const Ref<Device> rack = MakeDevice("Rack");
		const Ref<Device> inner = MakeDevice("Phaser");
		const ChainID chain = rack->GetRack()->chains.front()->id;
		document.Apply("Test", [&](Draft& draft) {
			edits::InsertDevice(draft, b, 0, eq);
			edits::InsertDevice(draft, b, 1, rack);
			edits::InsertDevice(draft, chain, 0, inner);
		});
		workspace.Update(document);
		const auto find = [&](const Ref<Device>& device) {
			const Workspace::Slot slot = workspace.FindSlot(document.Get(), *device);
			return std::pair(slot.owner, slot.index);
		};
		const Ref<Device> limiter = MakeDevice("Limiter");
		workspace.SelectTrack(b);
		EXPECT_EQ(find(limiter), std::pair(OwnerID(b), (usize)-1));
		workspace.SelectDevice(b, eq->id);
		EXPECT_EQ(find(limiter), std::pair(OwnerID(b), (usize)1));
		workspace.SelectDevice(b, inner->id);
		EXPECT_EQ(find(limiter), std::pair(OwnerID(chain), (usize)1));
	}

	TEST_F(WorkspaceTest, SecondInstrumentNeedsNewTrack) {
		PluginRef ref;
		ref.name = "Synth";
		ref.instrument = true;
		const Ref<Device> synth = MakePluginDevice(ref);
		const auto find = [&](TrackID track) {
			workspace.SelectTrack(track);
			return workspace.FindSlot(document.Get(), *synth);
		};
		document.Apply("Test", [&](Draft& draft) {
			edits::InsertDevice(draft, a, 0, MakeDevice("EQEight"));
			edits::InsertDevice(draft, b, 0, MakePluginDevice(ref));
			edits::AddAudioClip(draft, c, 0.0, {}, "Sound");
		});
		workspace.Update(document);
		EXPECT_EQ(find(a).owner, OwnerID(a));
		EXPECT_EQ(find(a).index, 0u);
		EXPECT_FALSE(find(b).owner);
		EXPECT_FALSE(find(c).owner);
		EXPECT_FALSE(find(document.Get().master->id).owner);
	}

	TEST_F(WorkspaceTest, DropsDeletedSelections) {
		ClipID first, second;
		DeviceID outer, inner;
		document.Apply("Fill", [&](Draft& draft) {
			first = edits::AddMIDIClip(draft, a, 0.0, 4.0, "First");
			second = edits::AddMIDIClip(draft, b, 0.0, 4.0, "Second");
			const Ref<Device> device = MakeDevice("Limiter");
			inner = device->id;
			edits::InsertDevice(draft, a, 0, device);
			outer = edits::GroupDevices(draft, {inner});
		});
		workspace.Update(document);
		workspace.clips.Set({first, second}, first);
		workspace.devices.Set({outer, inner}, inner);
		document.Apply("Remove", [&](Draft& draft) {
			edits::DeleteClips(draft, {first});
			edits::RemoveDevices(draft, {inner});
		});
		workspace.Update(document);
		EXPECT_EQ(workspace.clips.Get(), std::vector{second});
		EXPECT_EQ(workspace.clips.GetFocus(), second);
		EXPECT_EQ(workspace.devices.Get(), std::vector{outer});
	}

	TEST_F(WorkspaceTest, SelectionBelongsToShownClip) {
		ClipID clip, other;
		NoteID note;
		PointID point;
		const ParamRef volume{a, (ParamKey)MixerParam::Volume, "Volume"};
		document.Apply("Fill", [&](Draft& draft) {
			clip = edits::AddMIDIClip(draft, a, 0.0, 4.0, "Clip", {{NoteID::New()}});
			other = edits::AddMIDIClip(draft, a, 4.0, 4.0, "Other");
			note = find::SequenceByID(draft.Get(), find::ClipByID(draft.Get(), clip).clip->GetMIDI()->sequence)->notes.front().id;
			point = edits::AddPoint(draft, volume, 1.0, -6.0);
		});
		workspace.Update(document);
		workspace.SelectClips(document.Get(), {clip, other}, clip);
		workspace.notes.Select(note);
		workspace.SelectClips(document.Get(), {clip});
		EXPECT_EQ(workspace.notes.Get(), std::vector{note});
		workspace.SelectClips(document.Get(), {other});
		EXPECT_TRUE(workspace.notes.IsEmpty());

		document.view.tracks[a].automation = true;
		workspace.SelectPoints(volume, {point});
		EXPECT_TRUE(workspace.clips.IsEmpty());
		document.Apply("Clear", [&](Draft& draft) { edits::ClearCurve(draft, volume); });
		workspace.Update(document);
		EXPECT_TRUE(workspace.points.IsEmpty());
	}

	TEST_F(WorkspaceTest, SelectedNotesFollowFocus) {
		ClipID clip, linked, other;
		NoteID note, second;
		document.Apply("Fill", [&](Draft& draft) {
			clip = edits::AddMIDIClip(draft, a, 0.0, 4.0, "Clip", {{NoteID::New(), 0.0}, {NoteID::New(), 1.0}});
			linked = edits::AddMIDIClip(draft, a, 4.0, 4.0, "Linked");
			other = edits::AddMIDIClip(draft, a, 8.0, 4.0, "Other");
			const SequenceID sequence = find::ClipByID(draft.Get(), clip).clip->GetMIDI()->sequence;
			draft.EditClip(linked)->content = MIDIClip{sequence, 4.0, 0.0};
			note = find::SequenceByID(draft.Get(), sequence)->notes[0].id;
			second = find::SequenceByID(draft.Get(), sequence)->notes[1].id;
		});
		workspace.SelectClips(document.Get(), {clip, linked, other}, clip);
		workspace.notes.Set({note, second}, note);
		workspace.Update(document);
		EXPECT_EQ(workspace.notes.GetCount(), 2u);
		workspace.clips.Focus(linked);
		workspace.Update(document);
		EXPECT_EQ(workspace.notes.GetCount(), 2u);
		document.Apply("Delete", [&](Draft& draft) { edits::DeleteNotes(draft, find::ClipByID(draft.Get(), clip).clip->GetMIDI()->sequence, {note}); });
		workspace.Update(document);
		EXPECT_EQ(workspace.notes.Get(), std::vector{second});
		workspace.clips.Focus(other);
		workspace.Update(document);
		EXPECT_TRUE(workspace.notes.IsEmpty());
	}

	TEST_F(WorkspaceTest, SelectedPointsAreOnShownCurve) {
		const ParamRef volume = {a, (ParamKey)MixerParam::Volume, {}};
		const PointID point = document.Apply("Add", [&](Draft& draft) { return edits::AddPoint(draft, volume, 1.0, -6.0); });
		TrackView& view = document.view.tracks[a];
		const auto select = [&] {
			view.automation = true;
			view.shown = volume;
			workspace.SelectPoints(volume, {point});
			workspace.Update(document);
			return workspace.points.GetCount();
		};
		EXPECT_EQ(select(), 1u);
		view.shown = {a, (ParamKey)MixerParam::Pan, {}};
		workspace.Update(document);
		EXPECT_TRUE(workspace.points.IsEmpty());
		EXPECT_FALSE(workspace.curve.owner);
		EXPECT_EQ(select(), 1u);
		view.automation = false;
		workspace.Update(document);
		EXPECT_TRUE(workspace.points.IsEmpty());
	}

	TEST_F(WorkspaceTest, SelectedDevicesAreOnShownTrack) {
		const Ref<Device> device = MakeDevice("Limiter");
		document.Apply("Insert", [&](Draft& draft) { edits::InsertDevice(draft, b, 0, device); });
		document.Apply("Move", [&](Draft& draft) { edits::MoveDevices(draft, {device->id}, a, 0); });
		workspace.SelectDevice(a, device->id);
		workspace.Update(document);
		EXPECT_EQ(workspace.devices.GetCount(), 1u);
		document.Undo();
		workspace.Update(document);
		EXPECT_TRUE(workspace.devices.IsEmpty());
		workspace.SelectDevice(b, device->id);
		workspace.tracks.Toggle(c);
		workspace.Update(document);
		EXPECT_TRUE(workspace.devices.IsEmpty());
	}

	TEST_F(WorkspaceTest, TrackChangeClearsDeviceSelection) {
		workspace.SelectDevice(a, DeviceID::New());
		workspace.SelectTrack(a);
		EXPECT_EQ(workspace.devices.GetCount(), 1u);
		workspace.SelectTrack(b);
		EXPECT_TRUE(workspace.devices.IsEmpty());
	}

	TEST(CommandTest, CommandsHaveUniqueIDsAndKeys) {
		std::set<std::string_view> ids;
		std::set<std::string> keys;
		u32 expected = 1;
		for (const CommandInfo& info : commands::GetAll()) {
			EXPECT_EQ((u32)info.command, expected++) << info.id;
			EXPECT_TRUE(ids.insert(info.id).second) << info.id;
			EXPECT_EQ(commands::FindByID(info.id), info.command);
			std::string_view rest = info.keys;
			while (!rest.empty()) {
				const usize end = rest.find('|');
				EXPECT_TRUE(keys.insert(std::string(rest.substr(0, end))).second) << rest;
				rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
			}
		}
		EXPECT_EQ(expected, (u32)Command::Count);
		EXPECT_EQ(commands::FindByID("nonsense"), Command::None);
	}

	TEST(CommandTest, ShortcutsMatchModifiers) {
		EXPECT_EQ(commands::FindByKeys({.key = "Z", .ctrl = true}), Command::Undo);
		EXPECT_EQ(commands::FindByKeys({.key = "Z", .ctrl = true, .shift = true}), Command::Redo);
		EXPECT_EQ(commands::FindByKeys({.key = "Y", .ctrl = true}), Command::Redo);
		EXPECT_EQ(commands::FindByKeys({.key = "Z"}), Command::None);
		EXPECT_EQ(commands::FindByKeys({.key = "Space"}), Command::TogglePlay);
		EXPECT_EQ(commands::FindByKeys({.key = "Space", .shift = true}), Command::None);
		EXPECT_EQ(commands::GetShortcut(Command::Redo), "Ctrl+Y");
		EXPECT_EQ(commands::GetShortcut(Command::ShowSettings), "Ctrl+,");
		EXPECT_EQ(commands::GetShortcut(Command::Stop), "");
	}
}
