#pragma once

#include "Base/Background.h"
#include "Host/PluginHost.h"
#include "Session/Document.h"
#include "Session/Recorder.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace daw {
	class Recovery {
	public:
		static constexpr f64 kInterval = 30.0;

		struct Copy {
			std::filesystem::path file;
			std::string name;
			std::filesystem::path original;
			std::filesystem::file_time_type time;
		};

		Recovery(std::filesystem::path folder, Document& document, const Recorder& recorder, PluginHost& plugins, Background& background);

		std::vector<Copy> Find() const;
		Status Restore(const Copy& copy, std::vector<std::string>& warnings);
		static void Discard(const Copy& copy);

		void Update(f64 seconds, bool busy);
		void Forget();
	private:
		static std::filesystem::path GetNote(const std::filesystem::path& file);
		static bool IsLeftBehind(const std::filesystem::path& file);
		bool IsStale(const Device& device) const;
		void Write();
		void StartOver();
		void DropRestored();

		std::filesystem::path mFolder;
		std::filesystem::path mFile;
		Document& mDocument;
		const Recorder& mRecorder;
		PluginHost& mPlugins;
		Background& mBackground;
		f64 mNext = -1.0;
		bool mAsking = false;
		std::vector<DeviceID> mAsk;
		std::unordered_map<DeviceID, const Device*> mAsked;
		Ref<Project> mWritten;
		std::filesystem::path mRestored;
		std::shared_ptr<std::atomic<bool>> mWanted = std::make_shared<std::atomic<bool>>(true);
		bool mWriting = false;
	};
}
