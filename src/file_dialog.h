#pragma once
#include <shobjidl.h>
#include <winrt/base.h>
#include <memory>
#include <string>

namespace file_dialog {
template<class Dialog>
winrt::com_ptr<Dialog> create(REFCLSID clsid, FILEOPENDIALOGOPTIONS add, FILEOPENDIALOGOPTIONS remove = 0) {
    winrt::com_ptr<Dialog> dialog;
    if (FAILED(CoCreateInstance(clsid,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(dialog.put())))) return {};
    FILEOPENDIALOGOPTIONS options{};
    if (FAILED(dialog->GetOptions(&options)) ||
        FAILED(dialog->SetOptions((options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | add) & ~remove))) return {};
    return dialog;
}

inline std::wstring choose(IFileDialog* dialog, HWND owner) {
    if (FAILED(dialog->Show(owner))) return {};
    winrt::com_ptr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.put()))) return {};
    PWSTR path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return {};
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> memory(path, CoTaskMemFree);
    return path;
}
}
