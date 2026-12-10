#pragma once
#include "mpv_client.h"
#include <shlobj.h>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include <roapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <systemmediatransportcontrolsinterop.h>
#pragma comment(lib, "windowsapp.lib")

namespace desktop {
inline constexpr UINT mediaButtonMessage = WM_APP + 30;
namespace media = winrt::Windows::Media;

class MediaControls {
    media::SystemMediaTransportControls controls_{nullptr};
    winrt::event_token button_{};
    bool tried_ = false;
    uint64_t generation_ = 0;
    std::wstring title_;
    bool paused_ = false, siblings_ = false, video_ = false;

public:
    bool enabled() const { return controls_ != nullptr; }
    bool current(uint64_t gen) const { return controls_ && gen == generation_; }

    void clear() {
        if (controls_) {
            try { controls_.ButtonPressed(button_); controls_.IsEnabled(false); }
            catch (const winrt::hresult_error&) {}
            controls_ = nullptr;
        }
        tried_ = false;
        title_.clear();
        ++generation_;
    }

    void sync(HWND owner, const std::wstring& title, bool video, bool paused, bool siblings) {
        if (!controls_ && tried_) return;
        try {
            const bool fresh = !controls_;
            if (fresh) {
                tried_ = true;
                auto factory = winrt::get_activation_factory<media::SystemMediaTransportControls,
                                                              ISystemMediaTransportControlsInterop>();
                winrt::check_hresult(factory->GetForWindow(owner, winrt::guid_of<media::SystemMediaTransportControls>(),
                                                            winrt::put_abi(controls_)));
                auto generation = ++generation_;
                button_ = controls_.ButtonPressed([owner, generation](auto const&, auto const& args) {
                    PostMessageW(owner, mediaButtonMessage, static_cast<WPARAM>(args.Button()), generation);
                });
                controls_.IsPlayEnabled(true);
                controls_.IsPauseEnabled(true);
                controls_.IsEnabled(true);
            }
            if (fresh || title_ != title || video_ != video) {
                auto info = controls_.DisplayUpdater();
                info.ClearAll();
                info.Type(video ? media::MediaPlaybackType::Video : media::MediaPlaybackType::Music);
                if (video) info.VideoProperties().Title(title);
                else info.MusicProperties().Title(title);
                info.Update();
                title_ = title;
                video_ = video;
            }
            if (fresh || siblings != siblings_) {
                controls_.IsNextEnabled(siblings);
                controls_.IsPreviousEnabled(siblings);
                siblings_ = siblings;
            }
            if (fresh || paused != paused_) {
                controls_.PlaybackStatus(paused ? media::MediaPlaybackStatus::Paused : media::MediaPlaybackStatus::Playing);
                paused_ = paused;
            }
        } catch (const winrt::hresult_error&) {
            clear();
            tried_ = true;
        }
    }
};

inline std::wstring startupCommand() {
    std::vector<wchar_t> path(32768);
    DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size()) return {};
    return L"\"" + std::wstring(path.data(), n) + L"\" --daemon";
}
inline constexpr wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline bool startsAtLogin() {
    wchar_t value[512]{};
    DWORD bytes = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, runKey, L"ZeroPlayer", RRF_RT_REG_SZ, nullptr, value, &bytes)
           == ERROR_SUCCESS && startupCommand() == value;
}
inline bool toggleStartup() {
    if (startsAtLogin()) return RegDeleteKeyValueW(HKEY_CURRENT_USER, runKey, L"ZeroPlayer") == ERROR_SUCCESS;
    auto cmd = startupCommand();
    if (cmd.empty() || cmd.size() >= 260) return false;
    return RegSetKeyValueW(HKEY_CURRENT_USER, runKey, L"ZeroPlayer", REG_SZ, cmd.c_str(),
                           static_cast<DWORD>((cmd.size()+1)*sizeof(wchar_t))) == ERROR_SUCCESS;
}

inline HRESULT selectInExplorer(const std::wstring& path) {
    PIDLIST_ABSOLUTE item = nullptr;
    HRESULT hr = SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr);
    if (SUCCEEDED(hr)) {
        hr = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        CoTaskMemFree(item);
    }
    return hr;
}

inline bool copyFrame(HWND owner, const mpv_node& raw) {
    if (raw.format != MPV_FORMAT_NODE_MAP || !raw.u.list) return false;
    const auto& map = *raw.u.list;
    int64_t w=0, h=0, stride=0;
    mpv_byte_array* data=nullptr;
    bool bgr=false;
    for (int i=0; i<map.num; ++i) {
        auto& v = map.values[i];
        const char* k = map.keys[i];
        if (v.format == MPV_FORMAT_INT64) {
            if (!strcmp(k,"w")) w=v.u.int64;
            else if (!strcmp(k,"h")) h=v.u.int64;
            else if (!strcmp(k,"stride")) stride=v.u.int64;
        } else if (v.format == MPV_FORMAT_BYTE_ARRAY && !strcmp(k,"data")) data=v.u.ba;
        else if (v.format == MPV_FORMAT_STRING && !strcmp(k,"format")) bgr=!strcmp(v.u.string,"bgr0");
    }
    if (!bgr || !data || !data->data || w < 1 || h < 1 || w > INT32_MAX || h > INT32_MAX ||
        stride == INT64_MIN) return false;
    const size_t pixels = static_cast<size_t>(w);
    const size_t sourceRow = 4*pixels;
    const uint64_t pitch = static_cast<uint64_t>(stride < 0 ? -stride : stride);
    if (pitch < sourceRow || data->size < sourceRow ||
        uint64_t(h-1) > (data->size-sourceRow)/pitch ||
        uint64_t(h-1) > uint64_t(PTRDIFF_MAX)/pitch) return false;
    // A 24-bit DIB avoids passing mpv's unspecified BGRX padding to chat apps as alpha.
    const size_t row = (3*pixels+3) & ~size_t(3);
    if (uint64_t(h) > (SIZE_MAX-sizeof(BITMAPINFOHEADER))/row) return false;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPINFOHEADER)+row*size_t(h));
    if (!memory) return false;
    auto* header = static_cast<BITMAPINFOHEADER*>(GlobalLock(memory));
    if (!header) { GlobalFree(memory); return false; }
    header->biSize=sizeof(*header); header->biWidth=static_cast<LONG>(w); header->biHeight=-static_cast<LONG>(h);
    header->biPlanes=1; header->biBitCount=24; header->biCompression=BI_RGB;
    auto* dest = reinterpret_cast<unsigned char*>(header+1);
    auto* source = static_cast<const unsigned char*>(data->data);
    for (int64_t y=0; y<h; ++y) {
        auto* out = dest+size_t(y)*row;
        auto* in = source+y*stride;
        for (size_t x=0; x<pixels; ++x) std::memcpy(out+3*x,in+4*x,3);
    }
    GlobalUnlock(memory);
    bool ok = false;
    if (OpenClipboard(owner)) {
        if (EmptyClipboard()) ok = SetClipboardData(CF_DIB,memory) != nullptr;
        CloseClipboard();
    }
    if (!ok) GlobalFree(memory);
    return ok;
}
}
