#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "clip_api.h"



#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Editing.h>
#include <winrt/Windows.Media.MediaProperties.h>
#include <winrt/Windows.Media.Transcoding.h>
#include <winrt/Windows.Storage.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <filesystem>

#include <string>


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

std::wstring exportClip(fs::path input, fs::path output, double start, double stop, bool autoNumber, bool& success) {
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
            for (unsigned n = 1; ; ++n) {
                auto target = output;
                if (n > 1) {
                    wchar_t suffix[24];
                    swprintf_s(suffix, L"-%02u.mp4", n);
                    target.replace_filename(output.stem().wstring() + suffix);
                }
                try {
                    scratch.RenameAsync(target.filename().wstring(), storage::NameCollisionOption::FailIfExists).get();
                } catch (const winrt::hresult_error& e) {
                    if (autoNumber && (e.code() == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) ||
                                       e.code() == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS))) continue;
                    throw;
                }
                success = true;
                return L"已导出 " + target.wstring();
            }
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

} // namespace

extern "C" __declspec(dllexport) BOOL WINAPI ExportClipV2(const wchar_t* input, const wchar_t* output,
    double start, double end, BOOL autoNumber, wchar_t* result, size_t capacity) {
    bool success = false;
    try {
        auto message = exportClip(input, output, start, end, autoNumber != FALSE, success);
        wcsncpy_s(result, capacity, message.c_str(), _TRUNCATE);
    } catch (...) {
        wcsncpy_s(result, capacity, L"无法启动 Windows 媒体编码服务。", _TRUNCATE);
    }
    return success;
}
