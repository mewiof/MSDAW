#include "Host/PluginLibrary.h"

#include <dlfcn.h>
#include <elf.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>

namespace daw {
	namespace {
		class ImageReader {
		public:
			explicit ImageReader(const std::filesystem::path& path) : mFile(path, std::ios::binary) {}

			std::optional<LibraryFile> Run() {
				u8 ident[EI_NIDENT] = {};
				if (!Read(0, ident) || std::memcmp(ident, ELFMAG, SELFMAG) != 0 || ident[EI_DATA] != ELFDATA2LSB)
					return std::nullopt;
				return ident[EI_CLASS] == ELFCLASS64 ? ReadImage<Elf64_Ehdr, Elf64_Shdr, Elf64_Sym>() : ReadImage<Elf32_Ehdr, Elf32_Shdr, Elf32_Sym>();
			}
		private:
			static constexpr usize kMostSymbols = 1 << 20;
			static constexpr usize kMostText = 64 << 20;

			template <typename Header, typename Section, typename Symbol>
			std::optional<LibraryFile> ReadImage() {
				Header header = {};
				if (!Read(0, header) || header.e_type != ET_DYN || header.e_shentsize != sizeof(Section))
					return std::nullopt;
				LibraryFile found;
				found.native = header.e_machine == EM_X86_64 && sizeof(Header) == sizeof(Elf64_Ehdr);
				std::vector<Section> sections(header.e_shnum);
				if (!ReadList(header.e_shoff, sections))
					return std::nullopt;
				for (const Section& section : sections) {
					if (section.sh_type != SHT_DYNSYM || section.sh_link >= sections.size())
						continue;
					const Section& strings = sections[section.sh_link];
					std::vector<Symbol> symbols(std::min<usize>(section.sh_size / sizeof(Symbol), kMostSymbols));
					std::vector<char> text(std::min<usize>(strings.sh_size, kMostText));
					if (!ReadList(section.sh_offset, symbols) || !ReadList(strings.sh_offset, text))
						return std::nullopt;
					text.push_back('\0');
					for (const Symbol& symbol : symbols) {
						if (symbol.st_shndx == SHN_UNDEF || symbol.st_name >= text.size())
							continue;
						if (const std::string_view name = text.data() + symbol.st_name; name.size() < 32)
							found.exports.emplace(name);
					}
				}
				return found;
			}

			bool ReadBytes(u64 at, void* out, usize size) {
				mFile.clear();
				mFile.seekg((std::streamoff)at);
				mFile.read((char*)out, (std::streamsize)size);
				return (usize)mFile.gcount() == size;
			}
			template <typename T>
			bool Read(u64 at, T& out) { return ReadBytes(at, &out, sizeof(T)); }
			template <typename T>
			bool ReadList(u64 at, std::vector<T>& out) { return ReadBytes(at, out.data(), out.size() * sizeof(T)); }

			std::ifstream mFile;
		};
	}

	std::string_view GetPluginExtension() {
		return ".so";
	}

	std::string_view GetBundleExtension() {
		return ".so";
	}

	std::string_view GetBundleFolder() {
		return "x86_64-linux";
	}

	std::vector<std::string> GetPluginFolders() {
		std::vector<std::string> folders;
		const char* home = std::getenv("HOME");
		for (const std::string name : {"vst3", "vst"}) {
			if (home)
				folders.push_back(std::format("{}/.{}", home, name));
			folders.push_back("/usr/lib/" + name);
			folders.push_back("/usr/local/lib/" + name);
		}
		return folders;
	}

	std::optional<LibraryFile> ReadLibraryFile(const std::filesystem::path& path) {
		return ImageReader(path).Run();
	}

	void* OpenLibrary(const std::filesystem::path& path, Status& status) {
		// lazy, some plugins have undefined symbols
		void* library = dlopen(path.c_str(), RTLD_LAZY | RTLD_LOCAL);
		status = library ? Status() : Status::Error(std::format("couldn't load it ({})", dlerror()));
		return library;
	}

	void* FindFunction(void* library, const char* name) {
		return dlsym(library, name);
	}

	bool EnterVST3(void* library) {
		const auto enter = (bool (*)(void*))FindFunction(library, "ModuleEntry");
		return !enter || enter(library);
	}
}
