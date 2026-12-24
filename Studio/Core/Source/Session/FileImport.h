#pragma once

#include "Media/SampleStore.h"
#include "Session/Document.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace daw {
	class FileImport {
	public:
		FileImport(Document& document, SampleStore& samples) : mDocument(document), mSamples(samples) {}

		void Add(const std::vector<std::filesystem::path>& files, TrackID track, f64 beat, TrackID after = {});
		void Update();
		bool IsBusy() const { return !mJobs.empty(); }

		struct Result {
			std::vector<ClipID> clips;
			std::vector<std::string> errors;
		};
		std::optional<Result> Take() { return std::exchange(mResult, std::nullopt); }
	private:
		struct Job {
			std::vector<std::filesystem::path> files;
			TrackID track;
			f64 beat = 0.0;
			TrackID after;
			u32 serial = 0;
		};
		void Insert(const Job& job);

		Document& mDocument;
		SampleStore& mSamples;
		std::vector<Job> mJobs;
		std::optional<Result> mResult;
	};
}
