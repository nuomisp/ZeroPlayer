#pragma once
#include <windows.h>
#include <oleauto.h>
#include <cmath>
#include <new>
#include <string>
#include <string_view>
#include <utility>

#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")

namespace extensions {
// New incompatible interfaces receive a different CLSID.
inline constexpr CLSID PlaybackV1 = {0x79875838, 0xc719, 0x4fee,
    {0x93, 0x83, 0x7e, 0xa9, 0x16, 0x4b, 0xa4, 0x97}};

struct Host {
    virtual std::wstring stateJson() const = 0;
    virtual std::wstring openLocalFile(const std::wstring& path) = 0;
    virtual bool setPaused(std::wstring_view mediaId, bool paused) = 0;
    virtual bool stepFrame(std::wstring_view mediaId, bool backward) = 0;
    virtual bool seekSeconds(std::wstring_view mediaId, double seconds) = 0;
};

// A fresh object is registered on each enable. External references to a revoked
// object can never reach the host again, even if another session has started.
class Endpoint final : public IDispatch {
public:
    static HRESULT enable(Host& host, Endpoint*& result) {
        if (result) return S_FALSE;
        auto* endpoint = new (std::nothrow) Endpoint(host);
        if (!endpoint) return E_OUTOFMEMORY;
        HRESULT hr = RegisterActiveObject(endpoint, PlaybackV1, ACTIVEOBJECT_STRONG, &endpoint->cookie_);
        if (FAILED(hr)) endpoint->Release();
        else result = endpoint;
        return hr;
    }

    static void disable(Endpoint*& active) {
        auto* endpoint = std::exchange(active, nullptr);
        if (!endpoint) return;
        endpoint->host_ = nullptr;
        RevokeActiveObject(endpoint->cookie_, nullptr);
        CoDisconnectObject(endpoint, 0);
        endpoint->Release();
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IDispatch) return E_NOINTERFACE;
        *out = static_cast<IDispatch*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* count) override {
        if (!count) return E_POINTER;
        *count = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return DISP_E_BADINDEX; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID iid, LPOLESTR* names, UINT count,
                                            LCID, DISPID* ids) override {
        if (iid != IID_NULL) return DISP_E_UNKNOWNINTERFACE;
        if (!names || !ids || !count || !names[0]) return E_INVALIDARG;
        for (UINT i = 0; i < count; ++i) ids[i] = DISPID_UNKNOWN;
        const wchar_t* methods[] = {L"GetState", L"OpenMedia", L"SetPaused", L"Seek", L"StepFrame"};
        for (DISPID id = 1; id <= 5; ++id)
            if (_wcsicmp(names[0], methods[id - 1]) == 0) ids[0] = id;
        return count == 1 && ids[0] != DISPID_UNKNOWN ? S_OK : DISP_E_UNKNOWNNAME;
    }

    HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID iid, LCID, WORD flags, DISPPARAMS* args,
                                     VARIANT* result, EXCEPINFO*, UINT*) override {
        if (result) VariantInit(result);
        if (!host_) return CO_E_OBJNOTCONNECTED;
        if (iid != IID_NULL) return DISP_E_UNKNOWNINTERFACE;
        if (!(flags & DISPATCH_METHOD) || id < 1 || id > 5) return DISP_E_MEMBERNOTFOUND;
        if (!args || (args->cArgs && !args->rgvarg)) return E_POINTER;
        if (args->cNamedArgs) return DISP_E_NONAMEDARGS;
        const UINT expected[] = {0, 1, 2, 2, 2};
        if (args->cArgs != expected[id - 1]) return DISP_E_BADPARAMCOUNT;
        try {
            if (id == 1) return putString(result, host_->stateJson());
            // IDispatch positional arguments are in reverse order.
            auto& first = args->rgvarg[args->cArgs - 1];
            if (first.vt != VT_BSTR) return DISP_E_TYPEMISMATCH;
            std::wstring text(first.bstrVal ? first.bstrVal : L"", SysStringLen(first.bstrVal));
            if (id == 2) return putString(result, host_->openLocalFile(text));
            auto& second = args->rgvarg[0];
            bool accepted;
            if (id == 3 || id == 5) {
                if (second.vt != VT_BOOL) return DISP_E_TYPEMISMATCH;
                accepted = id == 3 ? host_->setPaused(text, second.boolVal != VARIANT_FALSE)
                                   : host_->stepFrame(text, second.boolVal != VARIANT_FALSE);
            } else {
                if (second.vt != VT_R8) return DISP_E_TYPEMISMATCH;
                if (!std::isfinite(second.dblVal) || second.dblVal < 0) return E_INVALIDARG;
                accepted = host_->seekSeconds(text, second.dblVal);
            }
            if (result) {
                result->vt = VT_BOOL;
                result->boolVal = accepted ? VARIANT_TRUE : VARIANT_FALSE;
            }
            return S_OK;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_FAIL;
        }
    }

private:
    explicit Endpoint(Host& host) : host_(&host) {}
    static HRESULT putString(VARIANT* result, const std::wstring& value) {
        if (!result) return S_OK;
        result->bstrVal = SysAllocStringLen(value.data(), static_cast<UINT>(value.size()));
        if (!result->bstrVal) return E_OUTOFMEMORY;
        result->vt = VT_BSTR;
        return S_OK;
    }

    LONG refs_ = 1;
    DWORD cookie_ = 0;
    Host* host_;
};

inline std::wstring quoteJson(std::wstring_view value) {
    static constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring out(1, L'"');
    for (wchar_t c : value) {
        if (c == L'"' || c == L'\\') out += L'\\';
        if (c < 0x20 || (c >= 0xd800 && c <= 0xdfff)) {
            out += L"\\u";
            for (int shift = 12; shift >= 0; shift -= 4) out += hex[(c >> shift) & 15];
        } else out += c;
    }
    return out + L'"';
}
}
