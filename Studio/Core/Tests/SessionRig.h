#pragma once

#include "Base/Process.h"
#include "Build.h"
#include "HostRig.h"
#include "Session/Session.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <thread>

namespace daw::test {
	class SessionRig {
	public:
		using Prepare = std::function<void(const std::filesystem::path& folder)>;
		explicit SessionRig(std::filesystem::path worker = {}, const Prepare& prepare = {}) : folder(MakeFolder(prepare)), session({folder, std::move(worker), 0}) {}
		~SessionRig() {
			session.New();
			std::error_code error;
			std::filesystem::remove_all(folder, error);
		}

		void Tick(u32 pictures = 1) {
			for (u32 i = 0; i < pictures; ++i) {
				seconds += 1.0 / 60.0;
				session.Update(seconds);
				Stereo out(800);
				session.GetEngine().Render(out.left.data(), out.right.data(), 800);
				peak = std::max(peak, GetPeak(out.left));
			}
		}
		void Settle() {
			do {
				Tick();
				session.GetBackground().Drain();
			} while (session.GetPlugins().IsLoading());
			Tick(3);
		}
		Session::ExportResult FinishExport() {
			for (;;) {
				Tick();
				if (std::optional<Session::ExportResult> result = session.TakeExportResult())
					return *result;
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		}

		Document& GetDocument() { return session.GetDocument(); }
		const Project& Get() { return GetDocument().Get(); }
		usize GetStep() { return GetDocument().GetHistory().GetIndex(); }
		template <typename Edit>
		auto Apply(Edit&& edit) { return GetDocument().Apply("Test", edit); }

		TrackID AddTrack(const std::string& name = "Bass") {
			return Apply([&](Draft& draft) { return edits::AddTrack(draft, {}, name); });
		}
		DeviceID Add(OwnerID owner, const Ref<Device>& device) {
			Apply([&](Draft& draft) { edits::InsertDevice(draft, owner, 1000, device); });
			return device->id;
		}
		DeviceID AddDevice(OwnerID owner, std::string_view type) { return Add(owner, MakeDevice(type)); }
		DeviceID AddPlugin(OwnerID owner, const std::string& file, const std::string& classID = {}) { return Add(owner, MakePluginDevice(MakeRef(file, classID))); }

		PluginInstance& GetPlugin(DeviceID device) { return *session.GetPlugins().Find(device); }
		const Plugin& GetStored(DeviceID device) { return *find::DeviceByID(Get(), device).device->GetPlugin(); }
		ParamRef GetParam(DeviceID device, u32 index) {
			const PluginParam& param = GetPlugin(device).GetParams()[index];
			return {device, param.key, param.name};
		}
		f64 GetValue(DeviceID device, u32 index) { return edits::GetParam(Get(), GetParam(device, index)).value_or(-1.0); }
		static DeviceID FindPlugin(const Project& project) {
			DeviceID found;
			find::ForEachTrack(project.tracks, [&](const Track& track, u32) {
				find::ForEachDevice(track.devices, [&](const Device& device) {
					if (device.GetPlugin())
						found = device.id;
				});
			});
			return found;
		}
		void Let(DeviceID device, TestPluginAct act, i32 index = 0, f64 value = 0.0) { PluginExports(GetPlugin(device).GetRef()).act(act, index, value); }
		void Do(DeviceID device, TestPluginAct act, i32 index = 0, f64 value = 0.0) {
			if (!GetPlugin(device).IsEditorOpen())
				EXPECT_TRUE(session.OpenEditor(device));
			Let(device, act, index, value);
		}

		std::filesystem::path MakeFile(const std::string& name, f64 length = 0.5) {
			const std::filesystem::path path = folder / TextPath(name);
			const Stereo tone = MakeSine((usize)(length * 48000.0), 440.0, 0.5);
			WaveWriter writer;
			EXPECT_TRUE(writer.Open(path, 48000, WaveFormat::Float32));
			EXPECT_TRUE(writer.Write(tone.left.data(), tone.right.data(), tone.GetFrames()));
			EXPECT_TRUE(writer.Close());
			return path;
		}
		ClipID AddFile(TrackID track, f64 start, const std::filesystem::path& path, f64 length = 0.5) {
			AudioClip audio;
			audio.path = PathText(path);
			audio.length = length;
			audio.fileLength = length;
			return Apply([&](Draft& draft) { return edits::AddAudioClip(draft, track, start, audio, "Audio"); });
		}

		std::filesystem::path folder;
		Session session;
		f64 seconds = 50.0;
		f64 peak = 0.0;
	private:
		static std::filesystem::path MakeFolder(const Prepare& prepare) {
			static u32 sCount = 0;
			const std::filesystem::path folder = std::filesystem::temp_directory_path() / std::format("MSDAWSession{}-{}", GetProcessNumber(), ++sCount);
			std::filesystem::create_directories(folder);
			if (prepare)
				prepare(folder);
			return folder;
		}
	};
}
