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

		workspace.SelectPoints(volume, {point});
		EXPECT_TRUE(workspace.clips.IsEmpty());
		document.Apply("Clear", [&](Draft& draft) { edits::ClearCurve(draft, volume); });
		workspace.Update(document);
		EXPECT_TRUE(workspace.points.IsEmpty());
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
