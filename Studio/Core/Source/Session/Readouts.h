#pragma once

#include "Devices/Analyzer.h"
#include "Engine/AudioEngine.h"
#include "Session/Document.h"

#include <memory>
#include <unordered_map>

namespace daw {
	class Readouts {
	public:
		Readouts(Document& document, AudioEngine& engine) : mDocument(document), mEngine(engine) {}
		Readouts(const Readouts&) = delete;
		Readouts& operator=(const Readouts&) = delete;

		void Update();
		AnalyzerReadout* Find(DeviceID device) const;
	private:
		Document& mDocument;
		AudioEngine& mEngine;
		Ref<Project> mProject;
		std::unordered_map<DeviceID, std::unique_ptr<AnalyzerReadout>> mReadouts;
	};
}
