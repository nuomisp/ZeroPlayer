#pragma once
#include <windows.h>
#include "../file_dialog.h"
#include <filesystem>
#include <string>
#include <vector>

namespace clip_output {
namespace fs = std::filesystem;
inline constexpr wchar_t key[] = L"Software\\ZeroPlayer\\Clip";
struct Defaults {
    std::wstring directory, stem;
};
inline Defaults read() {
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER,key,L"Destination",RRF_RT_REG_SZ,nullptr,nullptr,&size) != ERROR_SUCCESS) return {};
    std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1);
    if (RegGetValueW(HKEY_CURRENT_USER,key,L"Destination",RRF_RT_REG_SZ,nullptr,buffer.data(),&size) != ERROR_SUCCESS) return {};
    std::wstring value(buffer.data());
    auto pos = value.find(L'|');
    return pos == value.npos ? Defaults{} : Defaults{value.substr(0,pos),value.substr(pos+1)};
}
inline bool save(const Defaults& d) {
    auto value = d.directory + L"|" + d.stem;
    return RegSetKeyValueW(HKEY_CURRENT_USER,key,L"Destination",REG_SZ,value.c_str(),
                           static_cast<DWORD>((value.size()+1)*sizeof(wchar_t))) == ERROR_SUCCESS;
}
inline fs::path target(const fs::path& source, const Defaults& d) {
    auto directory = d.directory.empty() ? source.parent_path() : fs::path(d.directory);
    auto stem = d.stem.empty() ? source.stem().wstring() + L"-片段" : d.stem;
    return directory / (stem + L".mp4");
}
inline bool choose(HWND owner, fs::path& output, Defaults& defaults) {
    auto dir = output.parent_path();
    auto picker = file_dialog::create<IFileSaveDialog>(__uuidof(FileSaveDialog),
        FOS_PATHMUSTEXIST | FOS_NOTESTFILECREATE, FOS_OVERWRITEPROMPT);
    constexpr COMDLG_FILTERSPEC mp4{L"MP4 视频 (*.mp4)", L"*.mp4"};
    if (!picker || FAILED(picker->SetFileTypes(1, &mp4)) ||
        FAILED(picker->SetDefaultExtension(L"mp4")) ||
        FAILED(picker->SetFileName(output.filename().c_str()))) return false;
    picker->SetTitle(L"将片段另存为新文件");
    winrt::com_ptr<IShellItem> folder;
    if (SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_PPV_ARGS(folder.put()))))
        picker->SetFolder(folder.get());
    auto selected = file_dialog::choose(picker.get(), owner);
    if (selected.empty()) return false;
    fs::path picked(selected);
    if (_wcsicmp(picked.parent_path().c_str(),dir.c_str())) defaults.directory = picked.parent_path().wstring();
    if (_wcsicmp(picked.filename().c_str(),output.filename().c_str())) defaults.stem = picked.stem().wstring();
    output = picked;
    return true;
}
}
