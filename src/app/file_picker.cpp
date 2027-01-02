#include "app/file_picker.h"
#include "app/window.h"
#include "game/ui/language.h"
#include <chrono>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

static std::filesystem::path askVideo(HWND owner, std::wstring title, std::wstring videos, std::wstring all) {
    std::filesystem::path chosen;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return chosen;
    {
        Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
        Microsoft::WRL::ComPtr<IShellItem> item;
        const COMDLG_FILTERSPEC types[] = {{videos.c_str(), L"*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.avi;*.wmv"}, {all.c_str(), L"*.*"}};
        PWSTR name = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))
            && SUCCEEDED(dialog->SetFileTypes(2, types)) && SUCCEEDED(dialog->SetTitle(title.c_str()))
            && SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item))
            && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
            chosen = name;
            CoTaskMemFree(name);
        }
    }
    CoUninitialize();
    return chosen;
}

void FilePicker::open(HWND owner) {
    if (!ui.unattended && !choice_.valid())
        choice_ = std::async(std::launch::async, askVideo, owner, windowText(tr("Choose the video of the song")),
            windowText(tr("Videos")), windowText(tr("All files")));
}

std::filesystem::path FilePicker::poll() {
    if (!choice_.valid() || choice_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return {};
    return choice_.get();
}

bool recycle(const std::filesystem::path& file) {
    std::wstring names = file.wstring();
    names.push_back(0);
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = names.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOF_WANTNUKEWARNING;
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
}
