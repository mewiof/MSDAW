#include "Host/PluginLibrary.h"

#include "Base/Text.h"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>

namespace daw {
	namespace {
		class ImageReader {
		public:
			explicit ImageReader(const std::filesystem::path& path) : mFile(path, std::ios::binary) {}

			bool Open() {
				IMAGE_DOS_HEADER dos = {};
				DWORD signature = 0;
				if (!Read(0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || !Read((u64)dos.e_lfanew, signature) || signature != IMAGE_NT_SIGNATURE)
					return false;
				const u64 headers = (u64)dos.e_lfanew + sizeof(signature);
				if (!Read(headers, mHeader))
					return false;
				const u64 sections = headers + sizeof(mHeader) + mHeader.SizeOfOptionalHeader;
				mSections.resize(std::min<usize>(mHeader.NumberOfSections, 96));
				for (usize i = 0; i < mSections.size(); ++i) {
					if (!Read(sections + i * sizeof(IMAGE_SECTION_HEADER), mSections[i]))
						return false;
				}
				if (IsNative()) {
					IMAGE_OPTIONAL_HEADER64 optional = {};
					if (!Read(headers + sizeof(mHeader), optional))
						return false;
					mExports = optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
				} else if (mHeader.Machine == IMAGE_FILE_MACHINE_I386) {
					IMAGE_OPTIONAL_HEADER32 optional = {};
					if (!Read(headers + sizeof(mHeader), optional))
						return false;
					mExports = optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
				}
				return true;
			}

			bool IsNative() const { return mHeader.Machine == IMAGE_FILE_MACHINE_AMD64; }

			std::set<std::string> GetExports() {
				std::set<std::string> names;
				IMAGE_EXPORT_DIRECTORY directory = {};
				const std::optional<u64> at = GetPlace(mExports);
				if (mExports == 0 || !at || !Read(*at, directory))
					return names;
				const std::optional<u64> table = GetPlace(directory.AddressOfNames);
				for (DWORD i = 0; table && i < std::min<DWORD>(directory.NumberOfNames, 65536); ++i) {
					DWORD address = 0;
					std::array<char, 32> name = {};
					if (!Read(*table + i * sizeof(address), address))
						break;
					if (const std::optional<u64> text = GetPlace(address)) {
						mFile.clear();
						mFile.seekg((std::streamoff)*text);
						mFile.read(name.data(), name.size() - 1);
						names.insert(name.data());
					}
				}
				return names;
			}
		private:
			template <typename T>
			bool Read(u64 at, T& out) {
				mFile.clear();
				mFile.seekg((std::streamoff)at);
				mFile.read((char*)&out, sizeof(T));
				return mFile.gcount() == sizeof(T);
			}

			std::optional<u64> GetPlace(DWORD address) const {
				for (const IMAGE_SECTION_HEADER& section : mSections) {
					if (address >= section.VirtualAddress && address < section.VirtualAddress + section.SizeOfRawData)
						return (u64)section.PointerToRawData + (address - section.VirtualAddress);
				}
				return std::nullopt;
			}

			std::ifstream mFile;
			IMAGE_FILE_HEADER mHeader = {};
			std::vector<IMAGE_SECTION_HEADER> mSections;
			DWORD mExports = 0;
		};
	}

	std::string_view GetPluginExtension() {
		return ".dll";
	}

	std::string_view GetBundleExtension() {
		return ".vst3";
	}

	std::string_view GetBundleFolder() {
		return "x86_64-win";
	}

	std::vector<std::string> GetPluginFolders() {
		std::vector<std::string> folders = {"C:\\Program Files\\VSTPlugins", "C:\\Program Files (x86)\\VSTPlugins", "C:\\Program Files\\Steinberg\\VSTPlugins", "C:\\Program Files\\Common Files\\VST3"};
		wchar_t* common = nullptr;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_UserProgramFilesCommon, KF_FLAG_DONT_VERIFY, nullptr, &common)))
			folders.push_back(PathText(std::filesystem::path(common) / "VST3"));
		CoTaskMemFree(common);
		return folders;
	}

	std::optional<LibraryFile> ReadLibraryFile(const std::filesystem::path& path) {
		ImageReader reader(path);
		if (!reader.Open())
			return std::nullopt;
		return LibraryFile{reader.IsNative(), reader.GetExports()};
	}

	void* OpenLibrary(const std::filesystem::path& path, Status& status) {
		const HMODULE library = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		status = library ? Status() : Status::Error(std::format("couldn't load it (error {})", GetLastError()));
		return library;
	}

	void* FindFunction(void* library, const char* name) {
		return (void*)GetProcAddress((HMODULE)library, name);
	}

	bool EnterVST3(void* library) {
		const auto enter = (bool(__stdcall*)())FindFunction(library, "InitDll");
		return !enter || enter();
	}
}
