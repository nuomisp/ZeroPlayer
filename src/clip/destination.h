#pragma once
#include <windows.h>
#include <commdlg.h>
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
    wchar_t selected[32768]{};
    wcscpy_s(selected,output.filename().c_str());
    auto dir = output.parent_path().wstring();
    OPENFILENAMEW picker{sizeof(picker)};
    picker.hwndOwner = owner;
    picker.lpstrFilter = L"MP4 视频 (*.mp4)\0*.mp4\0";
    picker.lpstrDefExt = L"mp4";
    picker.lpstrFile = selected;
    picker.nMaxFile = static_cast<DWORD>(std::size(selected));
    picker.lpstrInitialDir = dir.c_str();
    picker.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_NOTESTFILECREATE;
    if (!GetSaveFileNameW(&picker)) return false;
    fs::path picked(selected);
    if (_wcsicmp(picked.parent_path().c_str(),dir.c_str())) defaults.directory = picked.parent_path().wstring();
    if (_wcsicmp(picked.filename().c_str(),output.filename().c_str())) defaults.stem = picked.stem().wstring();
    output = picked;
    return true;
}
}
