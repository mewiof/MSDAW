#pragma once

#include "Base/Background.h"
#include "Host/PluginHost.h"
#include "Session/Document.h"

#include <filesystem>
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

		Recovery(std::filesystem::path folder, Document& document, PluginHost& plugins, Background& background) : mFolder(std::move(folder)), mDocument(document), mPlugins(plugins), mBackground(background) {}

		std::vector<Copy> Find() const;
		Status Restore(const Copy& copy, std::vector<std::string>& warnings);
		static void Discard(const Copy& copy);

		void Update(f64 seconds, bool busy);
		void Forget();
	private:
		std::filesystem::path GetFile() const;
		static std::filesystem::path GetNote(const std::filesystem::path& file);
		static bool IsLeftBehind(const std::filesystem::path& file);
		bool IsStale(const Device& device);
		void Write();
		void DropRestored();

		std::filesystem::path mFolder;
		Document& mDocument;
		PluginHost& mPlugins;
		Background& mBackground;
		f64 mNext = -1.0;
		bool mAsking = false;
		std::vector<DeviceID> mAsk;
		std::unordered_map<DeviceID, const Device*> mAsked;
		Ref<Project> mWritten;
		std::filesystem::path mRestored;
		u32 mGeneration = 0;
		bool mWriting = false;
	};
}
