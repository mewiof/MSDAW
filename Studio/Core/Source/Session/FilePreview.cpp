#include "Session/FilePreview.h"

#include "Media/Decoder.h"

namespace daw {
	void FilePreview::Play(const std::filesystem::path& file) {
		Stop();
		mFile = file;
		mLoading = true;
		mError.clear();
		struct Loaded {
			std::shared_ptr<Sample> sample = std::make_shared<Sample>();
			Status status;
		};
		const u32 number = *mNewest;
		mBackground.Run(
			[file, number, newest = mNewest] {
				Loaded loaded;
				if (number == *newest)
					loaded.status = LoadSample(file, *loaded.sample);
				return loaded;
			},
			[this, number](Loaded loaded) {
				if (number != *mNewest)
					return;
				mLoading = false;
				if (loaded.status) {
					mEngine.PlayPreview(std::move(loaded.sample));
				} else {
					mFile.clear();
					mError = std::move(loaded.status.message);
				}
			});
	}

	void FilePreview::Stop() {
		++*mNewest;
		mFile.clear();
		mLoading = false;
		mEngine.GetPreview().Stop();
	}

	void FilePreview::Update() {
		if (!mLoading && !mEngine.GetPreview().GetSample())
			mFile.clear();
	}
}
