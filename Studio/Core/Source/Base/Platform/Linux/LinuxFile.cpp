#include "Base/File.h"

#include "Base/Text.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>

namespace daw {
	namespace {
		class Handle {
		public:
			explicit Handle(int file) : mFile(file) {}
			~Handle() {
				if (mFile >= 0)
					close(mFile);
			}
			Handle(const Handle&) = delete;
			Handle& operator=(const Handle&) = delete;
			explicit operator bool() const { return mFile >= 0; }
			int Get() const { return mFile; }
		private:
			int mFile;
		};
	}

	static std::string LastErrorText() {
		return std::system_category().message(errno);
	}

	std::filesystem::path GetAppFolder() {
		const char* config = std::getenv("XDG_CONFIG_HOME");
		if (config && config[0] == '/')
			return std::filesystem::path(config) / "MSDAW";
		const char* home = std::getenv("HOME");
		return (home && home[0] == '/' ? std::filesystem::path(home) / ".config" : std::filesystem::temp_directory_path()) / "MSDAW";
	}

	Status ReadFile(const std::filesystem::path& path, std::string& out) {
		out.clear();
		const Handle file(open(path.c_str(), O_RDONLY | O_CLOEXEC));
		struct stat info = {};
		if (!file || fstat(file.Get(), &info) != 0)
			return Status::Error("Can't open " + PathText(path) + ": " + LastErrorText());
		if (S_ISDIR(info.st_mode))
			return Status::Error("Can't open " + PathText(path) + ": it's a folder");
		out.resize((usize)info.st_size);
		usize done = 0;
		while (done < out.size()) {
			const ssize_t count = read(file.Get(), out.data() + done, out.size() - done);
			if (count < 0 && errno == EINTR)
				continue;
			if (count < 0)
				return Status::Error("Can't read " + PathText(path) + ": " + LastErrorText());
			if (count == 0)
				break;
			done += (usize)count;
		}
		out.resize(done);
		return {};
	}

	bool MoveOver(const std::filesystem::path& from, const std::filesystem::path& to) {
		return rename(from.c_str(), to.c_str()) == 0;
	}

	Status WriteFileAtomic(const std::filesystem::path& path, std::string_view data) {
		std::error_code error;
		// a rename would replace the link
		std::filesystem::path target = std::filesystem::is_symlink(path, error) ? std::filesystem::canonical(path, error) : path;
		if (target.empty())
			target = path;
		const std::filesystem::path temporary = GetTemporaryPath(target);
		const auto fail = [&](const char* what) {
			const std::string reason = LastErrorText();
			unlink(temporary.c_str());
			return Status::Error(what + PathText(path) + ": " + reason);
		};
		{
			const Handle file(open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666));
			if (!file)
				return Status::Error("Can't write " + PathText(path) + ": " + LastErrorText());
			if (struct stat before = {}; stat(target.c_str(), &before) == 0)
				fchmod(file.Get(), before.st_mode & 0777);
			while (!data.empty()) {
				const ssize_t count = write(file.Get(), data.data(), data.size());
				if (count < 0 && errno == EINTR)
					continue;
				if (count <= 0)
					return fail("Can't write ");
				data.remove_prefix((usize)count);
			}
			if (fsync(file.Get()) != 0)
				return fail("Can't write ");
		}
		if (!MoveOver(temporary, target))
			return fail("Can't replace ");
		if (const Handle folder(open(target.has_parent_path() ? target.parent_path().c_str() : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC)); folder)
			fsync(folder.Get());
		return {};
	}

	std::FILE* OpenToWrite(const std::filesystem::path& path) {
		return std::fopen(path.c_str(), "wbe");
	}

	FileStamp GetFileStamp(const std::filesystem::path& path) {
		struct stat info = {};
		if (stat(path.c_str(), &info) != 0)
			return {};
		return {(u64)info.st_size, (i64)info.st_mtim.tv_sec * 1'000'000'000 + info.st_mtim.tv_nsec};
	}

	bool IsHidden(const std::filesystem::path& path) {
		return path.filename().native().starts_with('.');
	}
}
