#include "Base/File.h"

#include "Base/Platform/Windows/WindowsText.h"

#include <algorithm>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace daw {
	namespace {
		class Handle {
		public:
			explicit Handle(HANDLE handle) : mHandle(handle) {}
			~Handle() { Close(); }
			Handle(const Handle&) = delete;
			Handle& operator=(const Handle&) = delete;
			explicit operator bool() const { return mHandle != INVALID_HANDLE_VALUE; }
			HANDLE Get() const { return mHandle; }
			void Close() {
				if (mHandle != INVALID_HANDLE_VALUE)
					CloseHandle(mHandle);
				mHandle = INVALID_HANDLE_VALUE;
			}
		private:
			HANDLE mHandle;
		};
	}

	static std::string LastErrorText() {
		const DWORD code = GetLastError();
		wchar_t* buffer = nullptr;
		const DWORD size = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, (LPWSTR)&buffer, 0, nullptr);
		std::string text = size > 0 ? ToUTF8(std::wstring_view(buffer, size)) : "error " + std::to_string(code);
		LocalFree(buffer);
		return std::string(Trim(text));
	}

	std::filesystem::path GetAppFolder() {
		wchar_t roaming[MAX_PATH] = {};
		const DWORD size = GetEnvironmentVariableW(L"APPDATA", roaming, MAX_PATH);
		return (size > 0 && size < MAX_PATH ? std::filesystem::path(roaming) : std::filesystem::temp_directory_path()) / "MSDAW";
	}

	Status ReadFile(const std::filesystem::path& path, std::string& out) {
		out.clear();
		const Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
		if (!file)
			return Status::Error("Can't open " + PathText(path) + ": " + LastErrorText());
		LARGE_INTEGER size{};
		GetFileSizeEx(file.Get(), &size);
		out.resize((usize)size.QuadPart);
		usize done = 0;
		while (done < out.size()) {
			DWORD count = 0;
			const DWORD chunk = (DWORD)std::min<usize>(out.size() - done, 1u << 30);
			if (!::ReadFile(file.Get(), out.data() + done, chunk, &count, nullptr))
				return Status::Error("Can't read " + PathText(path) + ": " + LastErrorText());
			if (count == 0)
				break;
			done += count;
		}
		out.resize(done);
		return {};
	}

	bool MoveOver(const std::filesystem::path& from, const std::filesystem::path& to) {
		constexpr u32 kPauses = 20;
		for (u32 i = 0; !MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); ++i) {
			const DWORD code = GetLastError();
			if (i == kPauses || (code != ERROR_ACCESS_DENIED && code != ERROR_SHARING_VIOLATION))
				return false;
			Sleep(50);
		}
		return true;
	}

	Status WriteFileAtomic(const std::filesystem::path& path, std::string_view data) {
		const std::filesystem::path temporary = GetTemporaryPath(path);
		{
			Handle file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
			if (!file)
				return Status::Error("Can't write " + PathText(path) + ": " + LastErrorText());
			usize done = 0;
			bool written = true;
			while (written && done < data.size()) {
				DWORD count = 0;
				const DWORD chunk = (DWORD)std::min<usize>(data.size() - done, 1u << 30);
				written = WriteFile(file.Get(), data.data() + done, chunk, &count, nullptr) && count > 0;
				done += count;
			}
			if (!written || !FlushFileBuffers(file.Get())) {
				const std::string reason = LastErrorText();
				file.Close();
				DeleteFileW(temporary.c_str());
				return Status::Error("Can't write " + PathText(path) + ": " + reason);
			}
		}
		if (!MoveOver(temporary, path)) {
			const std::string reason = LastErrorText();
			DeleteFileW(temporary.c_str());
			return Status::Error("Can't replace " + PathText(path) + ": " + reason);
		}
		return {};
	}

	std::FILE* OpenToWrite(const std::filesystem::path& path) {
		std::FILE* file = nullptr;
		_wfopen_s(&file, path.c_str(), L"wb");
		return file;
	}

	FileStamp GetFileStamp(const std::filesystem::path& path) {
		WIN32_FILE_ATTRIBUTE_DATA data{};
		if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
			return {};
		return {
			(u64)data.nFileSizeHigh << 32 | data.nFileSizeLow,
			(i64)((u64)data.ftLastWriteTime.dwHighDateTime << 32 | data.ftLastWriteTime.dwLowDateTime)};
	}

	bool IsHidden(const std::filesystem::path& path) {
		const DWORD attributes = GetFileAttributesW(path.c_str());
		return attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
	}
}
