// Windows integration test. The caller supplies an empty temporary output directory.
#define NOMINMAX
#include "../src/clip/selection.h"
#include "../src/clip/clip_api.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Media.Editing.h>
#include <winrt/Windows.Media.Transcoding.h>
#include <chrono>
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;
namespace editing = winrt::Windows::Media::Editing;
namespace storage = winrt::Windows::Storage;
using namespace std::chrono_literals;

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 1;
    ClipSelection range{0, 2};
    range.mark(1.5);
    range.mark(0.25);
    range.mark(1.25);
    if (range.start != .25 || range.end != 1.25) return 2;
    winrt::init_apartment();
    try {
        auto folder = storage::StorageFolder::GetFolderFromPathAsync(argv[2]).get();
        auto sample = folder.CreateFileAsync(L"素材.mp4").get();
        editing::MediaComposition composition;
        composition.Clips().Append(editing::MediaClip::CreateFromColor({255,20,80,160},2s));
        if (composition.RenderToFileAsync(sample).get() != winrt::Windows::Media::Transcoding::TranscodeFailureReason::None) return 3;
        auto module = LoadLibraryW(argv[1]);
        auto encode = module ? reinterpret_cast<ExportClipFn>(GetProcAddress(module,"ExportClipV2")) : nullptr;
        if (!encode) return 4;
        auto output = fs::path(argv[2]) / L"片段.mp4";
        for (int i=0; i<2; ++i) {
            wchar_t message[1024]{};
            if (!encode(sample.Path().c_str(),output.c_str(),range.start,range.end,TRUE,message,std::size(message))) {
                std::wcerr << message << std::endl;
                return 5;
            }
        }
        FreeLibrary(module);
        for (auto name : {L"片段.mp4",L"片段-02.mp4"}) {
            auto file = folder.GetFileAsync(name).get();
            auto duration = editing::MediaClip::CreateFromFileAsync(file).get().OriginalDuration();
            if (duration < 900ms || duration > 1100ms) return 6;
        }
    } catch (const winrt::hresult_error& e) {
        std::wcerr << std::hex << e.code().value << L" " << e.message().c_str() << std::endl;
        return 7;
    }
    return 0;
}
