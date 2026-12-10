#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "clip_api.h"
#include "controls.h"
#include <commctrl.h>
#include <commdlg.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Editing.h>
#include <winrt/Windows.Media.MediaProperties.h>
#include <winrt/Windows.Media.Transcoding.h>
#include <winrt/Windows.Storage.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <future>
#include <string>
#include <thread>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "ole32.lib")

namespace {
namespace fs = std::filesystem;
namespace storage = winrt::Windows::Storage;
namespace editing = winrt::Windows::Media::Editing;
using winrt::Windows::Foundation::TimeSpan;
using winrt::Windows::Media::Transcoding::TranscodeFailureReason;

struct Editor {
    const ClipSourceV1& source;
    double cursor;
    std::future<std::wstring> result;
    std::jthread worker;
};

std::wstring formatSeconds(double seconds) {
    wchar_t buffer[64];
    swprintf_s(buffer, L"%.3f", seconds);
    return buffer;
}

double readSeconds(HWND dialog, int id) {
    wchar_t text[48]{};
    GetDlgItemTextW(dialog, id, text, static_cast<int>(std::size(text)));
    wchar_t* end = nullptr;
    double value = wcstod(text, &end);
    return end != text && !*end && std::isfinite(value) ? value : -1;
}

std::wstring exportClip(fs::path input, fs::path output, double start, double stop) {
    winrt::init_apartment();
    struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
    storage::StorageFile scratch{nullptr};
    std::wstring error;
    try {
        auto file = storage::StorageFile::GetFileFromPathAsync(input.wstring()).get();
        auto clip = editing::MediaClip::CreateFromFileAsync(file).get();
        auto duration = clip.OriginalDuration();
        auto toTime = [](double seconds) { return TimeSpan{std::llround(seconds * 1e7)}; };
        auto end = std::min(duration, toTime(stop));
        if (end <= toTime(start)) return L"入点超出视频时长。";
        clip.TrimTimeFromStart(toTime(start));
        clip.TrimTimeFromEnd(duration - end);

        editing::MediaComposition composition;
        composition.Clips().Append(clip);
        auto folder = storage::StorageFolder::GetFolderFromPathAsync(output.parent_path().wstring()).get();
        GUID id{};
        winrt::check_hresult(CoCreateGuid(&id));
        wchar_t guidText[40]{};
        StringFromGUID2(id, guidText, static_cast<int>(std::size(guidText)));
        auto tmpName = std::wstring(guidText) + L".mp4";
        scratch = folder.CreateFileAsync(tmpName, storage::CreationCollisionOption::FailIfExists).get();
        auto reason = composition.RenderToFileAsync(scratch, editing::MediaTrimmingPreference::Precise).get();
        if (reason == TranscodeFailureReason::None) {
            scratch.RenameAsync(output.filename().wstring(), storage::NameCollisionOption::FailIfExists).get();
            return L"已导出 " + output.wstring();
        }
        error = L"导出失败，Windows 编解码器无法处理这段素材。";
    } catch (const winrt::hresult_error& ex) {
        error = L"导出失败：" + std::wstring(ex.message().c_str());
    } catch (...) {
        error = L"导出失败。";
    }
    if (scratch) {
        try { scratch.DeleteAsync(storage::StorageDeleteOption::PermanentDelete).get(); }
        catch (...) { error += L" 临时文件清理失败。"; }
    }
    return error;
}

void setBusy(HWND dialog, bool busy) {
    for (int id : {IDC_TIMELINE, IDC_IN, IDC_OUT, IDC_MARK_IN, IDC_MARK_OUT, IDC_SAVE, IDCANCEL})
        EnableWindow(GetDlgItem(dialog, id), !busy);
}

void save(HWND dialog, Editor& editor) {
    double start = readSeconds(dialog, IDC_IN);
    double stop = readSeconds(dialog, IDC_OUT);
    // The UI rounds to milliseconds, while the player's duration can be sub-millisecond.
    if (start < 0 || stop <= start || stop > editor.source.duration + 0.00051) {
        SetDlgItemTextW(dialog, IDC_STATUS, L"请检查入点和出点，选段必须在视频时长内。");
        return;
    }
    fs::path input(editor.source.path);
    wchar_t selected[32768]{};
    auto suggested = input.stem().wstring() + L"-片段.mp4";
    wcscpy_s(selected, suggested.c_str());
    auto directory = input.parent_path().wstring();
    OPENFILENAMEW picker{sizeof(picker)};
    picker.hwndOwner = dialog;
    picker.lpstrFilter = L"MP4 视频 (*.mp4)\0*.mp4\0";
    picker.lpstrDefExt = L"mp4";
    picker.lpstrFile = selected;
    picker.nMaxFile = static_cast<DWORD>(std::size(selected));
    picker.lpstrInitialDir = directory.c_str();
    picker.lpstrTitle = L"将片段另存为新文件";
    picker.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_NOTESTFILECREATE;
    if (!GetSaveFileNameW(&picker)) return;
    if (GetFileAttributesW(selected) != INVALID_FILE_ATTRIBUTES) {
        SetDlgItemTextW(dialog, IDC_STATUS, L"该文件已存在，请为片段选择新名称。");
        return;
    }
    if (_wcsicmp(fs::path(selected).extension().c_str(), L".mp4") != 0) {
        SetDlgItemTextW(dialog, IDC_STATUS, L"请使用 .mp4 文件扩展名。");
        return;
    }
    if (!SetTimer(dialog, 1, 200, nullptr)) return;
    try {
        std::packaged_task<std::wstring()> task([input, output = fs::path(selected), start, stop] {
            return exportClip(input, output, start, stop);
        });
        auto result = task.get_future();
        editor.worker = std::jthread(std::move(task));
        editor.result = std::move(result);
    } catch (...) {
        KillTimer(dialog, 1);
        SetDlgItemTextW(dialog, IDC_STATUS, L"无法启动导出，请重试。");
        return;
    }
    setBusy(dialog, true);
    SetDlgItemTextW(dialog, IDC_STATUS, L"正在导出片段…");
}

void updateCursor(HWND dialog, Editor& editor) {
    auto label = formatSeconds(editor.cursor) + L" / " + formatSeconds(editor.source.duration) + L" 秒";
    SetDlgItemTextW(dialog, IDC_CURSOR, label.c_str());
}

INT_PTR CALLBACK dialogProc(HWND dialog, UINT message, WPARAM w, LPARAM l) {
    auto* editor = reinterpret_cast<Editor*>(GetWindowLongPtrW(dialog, DWLP_USER));
    constexpr int steps = 100000;
    if (message == WM_INITDIALOG) {
        editor = reinterpret_cast<Editor*>(l);
        SetWindowLongPtrW(dialog, DWLP_USER, l);
        SetDlgItemTextW(dialog, IDC_SOURCE, editor->source.path);
        SetDlgItemTextW(dialog, IDC_IN, formatSeconds(editor->cursor).c_str());
        SetDlgItemTextW(dialog, IDC_OUT, formatSeconds(editor->source.duration).c_str());
        for (int id : {IDC_IN, IDC_OUT}) SendDlgItemMessageW(dialog, id, EM_SETLIMITTEXT, 30, 0);
        SendDlgItemMessageW(dialog, IDC_TIMELINE, TBM_SETRANGEMAX, TRUE, steps);
        SendDlgItemMessageW(dialog, IDC_TIMELINE, TBM_SETPOS, TRUE,
                            std::llround(steps * editor->cursor / editor->source.duration));
        updateCursor(dialog, *editor);
        RECT parent{}, panel{};
        MONITORINFO monitor{sizeof(monitor)};
        if (GetWindowRect(GetParent(dialog), &parent) && GetWindowRect(dialog, &panel) &&
            GetMonitorInfoW(MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST), &monitor)) {
            const auto& work = monitor.rcWork;
            LONG width = panel.right - panel.left, height = panel.bottom - panel.top;
            LONG x = parent.right + width <= work.right ? parent.right : parent.right - width;
            LONG y = parent.bottom + height <= work.bottom ? parent.bottom : parent.bottom - height;
            x = std::clamp(x, work.left, std::max(work.left, work.right - width));
            y = std::clamp(y, work.top, std::max(work.top, work.bottom - height));
            SetWindowPos(dialog, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return TRUE;
    }
    if (!editor) return FALSE;
    switch (message) {
    case WM_HSCROLL: {
        auto position = SendDlgItemMessageW(dialog, IDC_TIMELINE, TBM_GETPOS, 0, 0);
        editor->cursor = editor->source.duration * position / steps;
        bool accepted = editor->source.seek(editor->source.context, editor->cursor);
        SetDlgItemTextW(dialog, IDC_STATUS, accepted ? L"" : L"播放器当前无法预览该位置。");
        updateCursor(dialog, *editor);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case IDC_MARK_IN: case IDC_MARK_OUT:
            SetDlgItemTextW(dialog, LOWORD(w) == IDC_MARK_IN ? IDC_IN : IDC_OUT, formatSeconds(editor->cursor).c_str());
            return TRUE;
        case IDC_SAVE:
            if (!editor->result.valid()) save(dialog, *editor);
            return TRUE;
        case IDCANCEL: SendMessageW(dialog, WM_CLOSE, 0, 0); return TRUE;
        }
        break;
    case WM_TIMER:
        if (editor->result.valid() && editor->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            editor->worker.join();
            KillTimer(dialog, 1);
            try { SetDlgItemTextW(dialog, IDC_STATUS, editor->result.get().c_str()); }
            catch (...) { SetDlgItemTextW(dialog, IDC_STATUS, L"无法启动 Windows 媒体导出服务。"); }
            setBusy(dialog, false);
        }
        return TRUE;
    case WM_CLOSE:
        if (!editor->result.valid()) EndDialog(dialog, 0);
        return TRUE;
    }
    return FALSE;
}
} // namespace

extern "C" __declspec(dllexport) void WINAPI ShowClipEditorV1(HMODULE module, HWND owner, const ClipSourceV1* source) {
    if (!source || !source->path || !source->seek || !std::isfinite(source->duration) || source->duration <= 0) return;
    Editor editor{*source, std::clamp(source->position, 0.0, source->duration), {}, {}};
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controls) ||
        DialogBoxParamW(module, MAKEINTRESOURCEW(IDD_CLIP), owner, dialogProc, reinterpret_cast<LPARAM>(&editor)) == -1)
        MessageBoxW(owner, L"无法打开剪辑窗口。", L"ZeroPlayer", MB_OK | MB_ICONERROR);
}
