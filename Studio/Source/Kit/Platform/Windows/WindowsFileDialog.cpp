#include "Kit/FileDialog.h"

#include "Base/Platform/Windows/WindowsText.h"

#include <windows.h>

#include <shobjidl.h>
#include <wrl/client.h>

namespace daw {
	namespace {
		using Microsoft::WRL::ComPtr;

		std::optional<std::filesystem::path> RunDialog(HWND window, const FileDialog::Settings& settings) {
			ComPtr<IFileDialog> dialog;
			const bool saves = settings.kind == FileDialog::Kind::Save;
			if (FAILED(CoCreateInstance(saves ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
				return std::nullopt;
			FILEOPENDIALOGOPTIONS options = 0;
			dialog->GetOptions(&options);
			options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
			if (settings.kind == FileDialog::Kind::Folder)
				options |= FOS_PICKFOLDERS;
			dialog->SetOptions(options);
			dialog->SetTitle(ToWide(settings.title).c_str());

			std::vector<std::pair<std::wstring, std::wstring>> names;
			for (const FileDialog::Filter& filter : settings.filters)
				names.push_back({ToWide(filter.name), ToWide(filter.pattern)});
			std::vector<COMDLG_FILTERSPEC> filters;
			for (const auto& [name, pattern] : names)
				filters.push_back({name.c_str(), pattern.c_str()});
			if (!filters.empty())
				dialog->SetFileTypes((UINT)filters.size(), filters.data());
			if (!settings.extension.empty())
				dialog->SetDefaultExtension(ToWide(settings.extension).c_str());
			if (!settings.name.empty())
				dialog->SetFileName(ToWide(settings.name).c_str());
			if (ComPtr<IShellItem> folder; !settings.folder.empty() && SUCCEEDED(SHCreateItemFromParsingName(settings.folder.c_str(), nullptr, IID_PPV_ARGS(&folder))))
				dialog->SetFolder(folder.Get());

			if (FAILED(dialog->Show(window)))
				return std::nullopt;
			ComPtr<IShellItem> item;
			PWSTR path = nullptr;
			if (FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
				return std::nullopt;
			std::filesystem::path picked(path);
			CoTaskMemFree(path);
			return picked;
		}
	}

	Status FileDialog::Show(void* window, const Settings& settings, std::atomic<unsigned long>& helper, std::optional<std::filesystem::path>& picked) {
		helper = GetCurrentThreadId();
		if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
			return Status::Error("couldn't open the file dialog");
		picked = RunDialog((HWND)window, settings);
		CoUninitialize();
		return {};
	}

	void FileDialog::Dismiss(unsigned long helper) {
		EnumThreadWindows(
			helper, [](HWND window, LPARAM) {
				PostMessageW(window, WM_CLOSE, 0, 0);
				return TRUE;
			},
			0);
		for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) {
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
	}
}
