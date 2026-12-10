#pragma once
#include <shobjidl.h>
#include <winrt/base.h>
#include <string>

namespace review {
struct FileIdentity {
    DWORD volume=0, high=0, low=0;
    bool operator==(const FileIdentity&) const = default;
};
inline bool identify(const wchar_t* path, FileIdentity& id) {
    HANDLE h=CreateFileW(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    BOOL ok=GetFileInformationByHandle(h,&info);
    CloseHandle(h);
    if (!ok || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
        (!info.nFileIndexHigh && !info.nFileIndexLow)) return false;
    id={info.dwVolumeSerialNumber,info.nFileIndexHigh,info.nFileIndexLow};
    return true;
}

struct RecycleSink : winrt::implements<RecycleSink,IFileOperationProgressSink> {
    explicit RecycleSink(FileIdentity id) : expected(id) {}
    FileIdentity expected;
    bool confirmed=false;
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags,IShellItem* item) noexcept override {
        if (!(flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) || !item) return E_ABORT;
        PWSTR path=nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) return E_ABORT;
        FileIdentity actual;
        bool same=identify(path,actual) && actual==expected;
        CoTaskMemFree(path);
        return same ? S_OK : E_ABORT;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD,IShellItem*,HRESULT hr,IShellItem* recycled) noexcept override {
        confirmed=SUCCEEDED(hr) && recycled!=nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE StartOperations() noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD,IShellItem*,LPCWSTR) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD,IShellItem*,LPCWSTR,HRESULT,IShellItem*) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD,IShellItem*,LPCWSTR) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD,IShellItem*,LPCWSTR,LPCWSTR,DWORD,HRESULT,IShellItem*) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT,UINT) noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() noexcept override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() noexcept override { return S_OK; }
};

inline bool recycle(HWND owner,const std::wstring& path,FileIdentity identity) {
    winrt::com_ptr<IFileOperation> op;
    winrt::com_ptr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(op.put()))) ||
        FAILED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(item.put())))) return false;
    auto sink=winrt::make_self<RecycleSink>(identity);
    BOOL aborted=TRUE;
    return SUCCEEDED(op->SetOwnerWindow(owner)) &&
           SUCCEEDED(op->SetOperationFlags(FOFX_RECYCLEONDELETE|FOFX_EARLYFAILURE|FOF_ALLOWUNDO|FOF_NOERRORUI|FOF_SILENT)) &&
           SUCCEEDED(op->DeleteItem(item.get(),sink.get())) && SUCCEEDED(op->PerformOperations()) &&
           SUCCEEDED(op->GetAnyOperationsAborted(&aborted)) && !aborted && sink->confirmed;
}
}
