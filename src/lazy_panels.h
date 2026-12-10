#pragma once
#include <windows.h>
#include <windowsx.h>
#include <shobjidl.h>
#include <d2d1.h>
#include <dwrite.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <deque>
#include <filesystem>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <cmath>
#include <algorithm>

// ============================================================================
// Lazy On-Demand Direct2D Panels with 120Hz Smooth Easing & Native Shell
// Thumbnail Cache Reuse (IShellItemImageFactory - Zero Custom Video Decoding!)
// ============================================================================

static constexpr UINT WM_LAZY_THUMB_READY = WM_APP + 20;
static constexpr UINT_PTR TIMER_PANEL_ANIM = 1;

class LazySpeedPopup {
public:
    HWND hwnd = nullptr;
    HWND ownerHwnd = nullptr;
    HINSTANCE hInst = nullptr;
    void (*onSelectSpeed)(double speed, void* user) = nullptr;
    void* userData = nullptr;

    void setup(HINSTANCE inst, HWND owner, void (*cb)(double, void*), void* user) {
        hInst = inst;
        ownerHwnd = owner;
        onSelectSpeed = cb;
        userData = user;
    }

    bool isOpen() const {
        return wantOpen_ && hwnd && IsWindowVisible(hwnd);
    }

    void toggle(RECT anchorScreenRect, double currentSpeed) {
        if (wantOpen_) hide();
        else show(anchorScreenRect, currentSpeed);
    }

    void show(RECT anchorScreenRect, double currentSpeed) {
        if (!ensureCreated()) return;
        currentSpeed_ = currentSpeed;
        anchorRect_ = anchorScreenRect;
        hoverIdx_ = -1;
        wantOpen_ = true;
        targetAlpha_ = 1.0f;
        SetTimer(hwnd, TIMER_PANEL_ANIM, 14, nullptr);
        repositionAndRender();
    }

    void updateIfOpen(RECT anchorScreenRect, double currentSpeed) {
        if (!wantOpen_ && currentAlpha_ <= 0.02f) return;
        if (IsRectEmpty(&anchorScreenRect) || IsIconic(ownerHwnd)) { hide(true); return; }
        if (EqualRect(&anchorRect_, &anchorScreenRect) && currentSpeed_ == currentSpeed) return;
        anchorRect_ = anchorScreenRect;
        currentSpeed_ = currentSpeed;
        repositionAndRender();
    }

    void hide(bool immediate = false) {
        wantOpen_ = false;
        targetAlpha_ = 0.0f;
        if (!hwnd) return;
        if (immediate) {
            currentAlpha_ = 0.0f;
            KillTimer(hwnd, TIMER_PANEL_ANIM);
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
        } else if (IsWindowVisible(hwnd)) {
            SetTimer(hwnd, TIMER_PANEL_ANIM, 14, nullptr);
        }
    }

    void shutdown() {
        hide(true);
        freeDib();
        if (font_) { font_->Release(); font_ = nullptr; }
        if (dcTarget_) { dcTarget_->Release(); dcTarget_ = nullptr; }
        if (dwrite_) { dwrite_->Release(); dwrite_ = nullptr; }
        if (d2d_) { d2d_->Release(); d2d_ = nullptr; }
        if (hwnd) { DestroyWindow(hwnd); hwnd = nullptr; }
    }

private:
    static constexpr int kSpeedCount = 7;
    static constexpr double kSpeeds[kSpeedCount] = { 3.0, 2.0, 1.5, 1.25, 1.0, 0.75, 0.5 };

    ID2D1Factory* d2d_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    ID2D1DCRenderTarget* dcTarget_ = nullptr;
    IDWriteTextFormat* font_ = nullptr;

    HDC memDc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HBITMAP oldBmp_ = nullptr;
    void* dibBits_ = nullptr;
    int dibW_ = 0;
    int dibH_ = 0;

    RECT anchorRect_{};
    double currentSpeed_ = 1.0;
    int hoverIdx_ = -1;
    float rowH_ = 30.0f;
    float padY_ = 8.0f;

    bool wantOpen_ = false;
    float currentAlpha_ = 0.0f;
    float targetAlpha_ = 0.0f;

    bool ensureCreated() {
        if (hwnd) return true;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_))) return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(&dwrite_)))) return false;

        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        if (FAILED(d2d_->CreateDCRenderTarget(&props, &dcTarget_))) return false;

        dwrite_->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                  12.5f, L"zh-CN", &font_);
        if (!font_) {
            dwrite_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                      12.5f, L"zh-CN", &font_);
        }
        if (font_) {
            font_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            font_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = &LazySpeedPopup::WndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ZeroPlayerLazySpeedPopup";
        RegisterClassExW(&wc);

        hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            wc.lpszClassName, L"", WS_POPUP,
            0, 0, 108, 226,
            ownerHwnd, nullptr, hInst, this);
        return hwnd != nullptr;
    }

    void ensureDib(int w, int h) {
        if (memDc_ && dibW_ == w && dibH_ == h) return;
        freeDib();
        HDC sdc = GetDC(nullptr);
        memDc_ = CreateCompatibleDC(sdc);
        ReleaseDC(nullptr, sdc);
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        dib_ = CreateDIBSection(memDc_, &bmi, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
        oldBmp_ = static_cast<HBITMAP>(SelectObject(memDc_, dib_));
        dibW_ = w; dibH_ = h;
    }

    void freeDib() {
        if (memDc_) {
            if (oldBmp_) SelectObject(memDc_, oldBmp_);
            if (dib_) DeleteObject(dib_);
            DeleteDC(memDc_);
            memDc_ = nullptr; dib_ = nullptr; oldBmp_ = nullptr; dibBits_ = nullptr;
            dibW_ = dibH_ = 0;
        }
    }

    void onAnimTick() {
        float diff = targetAlpha_ - currentAlpha_;
        if (std::fabs(diff) < 0.025f) {
            currentAlpha_ = targetAlpha_;
            KillTimer(hwnd, TIMER_PANEL_ANIM);
            if (currentAlpha_ <= 0.01f) {
                ShowWindow(hwnd, SW_HIDE);
                return;
            }
        } else {
            currentAlpha_ += diff * 0.36f;
        }
        repositionAndRender();
    }

    void repositionAndRender() {
        if (!hwnd || !ownerHwnd || (!wantOpen_ && currentAlpha_ == 0.0f)) return;
        float s = GetDpiForWindow(ownerHwnd) / 96.0f;
        rowH_ = 29.0f * s;
        padY_ = 7.0f * s;

        int w = static_cast<int>(112 * s);
        int h = static_cast<int>(padY_ * 2 + rowH_ * kSpeedCount);
        int x = (anchorRect_.left + anchorRect_.right) / 2 - w / 2;
        int y = anchorRect_.top - h - static_cast<int>(8 * s);

        ensureDib(w, h);
        D2D1_COLOR_F accent = GetFluentDarkAccentColor();

        RECT rcBind = { 0, 0, w, h };
        dcTarget_->BindDC(memDc_, &rcBind);
        dcTarget_->SetDpi(96.0f, 96.0f);
        dcTarget_->BeginDraw();
        dcTarget_->Clear(D2D1::ColorF(0, 0, 0, 0.0f));

        ID2D1SolidColorBrush* br = nullptr;
        dcTarget_->CreateSolidColorBrush(D2D1::ColorF(0.149f, 0.149f, 0.149f, 0.96f), &br);

        D2D1_ROUNDED_RECT card = D2D1::RoundedRect(
            D2D1::RectF(1.0f, 1.0f, w - 1.0f, h - 1.0f), 8.0f * s, 8.0f * s);
        dcTarget_->FillRoundedRectangle(card, br);
        br->SetColor(D2D1::ColorF(1, 1, 1, 0.085f));
        dcTarget_->DrawRoundedRectangle(card, br, 1.0f * s);

        for (int i = 0; i < kSpeedCount; ++i) {
            float ry = padY_ + i * rowH_;
            D2D1_RECT_F rRow = D2D1::RectF(5.0f * s, ry + 1.5f * s, w - 5.0f * s, ry + rowH_ - 1.5f * s);
            bool active = std::fabs(currentSpeed_ - kSpeeds[i]) < 0.02;

            if (active) {
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, hoverIdx_ == i ? 0.11f : 0.075f));
                dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(rRow, 4.5f * s, 4.5f * s), br);
                // Authentic WinUI 3 3px vertical left selection pill
                br->SetColor(accent);
                dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(5.5f * s, ry + 7.5f * s, 8.5f * s, ry + rowH_ - 7.5f * s),
                    1.5f * s, 1.5f * s), br);
            } else if (hoverIdx_ == i) {
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.065f));
                dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(rRow, 4.5f * s, 4.5f * s), br);
            }

            wchar_t label[32];
            if (std::fabs(kSpeeds[i] - 1.0) < 0.01) swprintf_s(label, L"正常 (1x)");
            else swprintf_s(label, L"%.2gx", kSpeeds[i]);

            br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, active ? 0.98f : 0.84f));
            if (font_) {
                dcTarget_->DrawTextW(label, (UINT32)wcslen(label), font_,
                    D2D1::RectF(16.0f * s, ry, w - 8.0f * s, ry + rowH_), br);
            }
        }

        br->Release();
        dcTarget_->EndDraw();

        BYTE alphaByte = static_cast<BYTE>(std::clamp(currentAlpha_ * 255.0f, 0.0f, 255.0f));
        SIZE szWnd = { w, h };
        POINT ptDst = { x, y };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, alphaByte, AC_SRC_ALPHA };

        PresentOverlay(hwnd, ptDst, szWnd, memDc_, bf);
    }

    int hitRow(int y) const {
        int idx = static_cast<int>((y - padY_) / rowH_);
        if (idx < 0 || idx >= kSpeedCount) return -1;
        return idx;
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<LazySpeedPopup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<LazySpeedPopup*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return TRUE;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_NCHITTEST:
            if (!self->wantOpen_) return HTTRANSPARENT;
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_TIMER:
            if (wParam == TIMER_PANEL_ANIM) self->onAnimTick();
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            int idx = self->hitRow(GET_Y_LPARAM(lParam));
            if (idx != self->hoverIdx_) {
                self->hoverIdx_ = idx;
                self->repositionAndRender();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (self->hoverIdx_ != -1) {
                self->hoverIdx_ = -1;
                self->repositionAndRender();
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (!self->wantOpen_) return 0;
            int idx = self->hitRow(GET_Y_LPARAM(lParam));
            if (idx >= 0 && idx < kSpeedCount) {
                double sp = kSpeeds[idx];
                self->currentSpeed_ = sp;
                if (self->onSelectSpeed) self->onSelectSpeed(sp, self->userData);
                self->hide(false);
            }
            return 0;
        }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

// ============================================================================
// Centered Virtualized Playlist Card with Native Windows Explorer Thumbnail
// Reuse (IShellItemImageFactory: SIIGBF_INCACHEONLY -> Shell Cache Fallback)
// ============================================================================

struct RawThumbPixels {
    std::wstring path;
    int w = 0;
    int h = 0;
    std::vector<uint32_t> bgraPremul;
};

class LazyPlaylistDrawer {
public:
    HWND hwnd = nullptr;
    HWND ownerHwnd = nullptr;
    HINSTANCE hInst = nullptr;
    void (*onSelectIndex)(int index, void* user) = nullptr;
    void* userData = nullptr;

    void setup(HINSTANCE inst, HWND owner, void (*cb)(int, void*), void* user) {
        hInst = inst;
        ownerHwnd = owner;
        onSelectIndex = cb;
        userData = user;
    }

    bool isOpen() const {
        return wantOpen_ && hwnd && IsWindowVisible(hwnd);
    }

    void toggle(RECT hudScreenRect, const std::vector<std::wstring>& files, int activeIndex, bool scanning) {
        if (wantOpen_) hide(false);
        else show(hudScreenRect, files, activeIndex, scanning);
    }

    void show(RECT hudScreenRect, const std::vector<std::wstring>& files, int activeIndex, bool scanning) {
        if (!ensureCreated()) return;
        hudAnchorRect_ = hudScreenRect;
        syncData(files, activeIndex, scanning, true);
        wantOpen_ = true;
        targetAlpha_ = 1.0f;
        SetTimer(hwnd, TIMER_PANEL_ANIM, 14, nullptr);
        repositionAndRender();
    }

    void updateDataIfOpen(const std::vector<std::wstring>& files, int activeIndex, bool scanning) {
        if (!wantOpen_ && currentAlpha_ <= 0.02f) return;
        bool countChanged = (files.size() != paths_.size());
        bool activeChanged = (activeIndex != activeIdx_);
        syncData(files, activeIndex, scanning, countChanged || activeChanged);
        repositionAndRender();
    }

    void syncPositionIfOpen(RECT hudScreenRect) {
        if (!wantOpen_ && currentAlpha_ <= 0.02f) return;
        if (EqualRect(&hudAnchorRect_, &hudScreenRect)) return;
        hudAnchorRect_ = hudScreenRect;
        repositionAndRender();
    }

    void hide(bool immediate = false) {
        wantOpen_ = false;
        targetAlpha_ = 0.0f;
        if (!hwnd) return;
        if (immediate) {
            currentAlpha_ = 0.0f;
            KillTimer(hwnd, TIMER_PANEL_ANIM);
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
        } else if (IsWindowVisible(hwnd)) {
            SetTimer(hwnd, TIMER_PANEL_ANIM, 14, nullptr);
        }
    }

    void releaseIdleSurfaces() {
        if (wantOpen_) return;
        {
            std::lock_guard<std::mutex> lock(thumbMtx_);
            thumbReqQueue_.clear();
            thumbDoneQueue_.clear();
        }
        clearThumbBitmaps();
        freeDib();
        paths_.clear();
        titles_.clear();
    }

    void shutdown() {
        hide(true);
        stopThumbWorker();
        clearThumbBitmaps();
        freeDib();
        if (fontHeader_) { fontHeader_->Release(); fontHeader_ = nullptr; }
        if (fontItem_) { fontItem_->Release(); fontItem_ = nullptr; }
        if (fontIndex_) { fontIndex_->Release(); fontIndex_ = nullptr; }
        if (dcTarget_) { dcTarget_->Release(); dcTarget_ = nullptr; }
        if (dwrite_) { dwrite_->Release(); dwrite_ = nullptr; }
        if (d2d_) { d2d_->Release(); d2d_ = nullptr; }
        if (hwnd) { DestroyWindow(hwnd); hwnd = nullptr; }
    }

private:
    ID2D1Factory* d2d_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    ID2D1DCRenderTarget* dcTarget_ = nullptr;
    IDWriteTextFormat* fontHeader_ = nullptr;
    IDWriteTextFormat* fontItem_ = nullptr;
    IDWriteTextFormat* fontIndex_ = nullptr;

    HDC memDc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HBITMAP oldBmp_ = nullptr;
    void* dibBits_ = nullptr;
    int dibW_ = 0;
    int dibH_ = 0;

    RECT hudAnchorRect_{};
    std::vector<std::wstring> paths_;
    std::vector<std::wstring> titles_;
    int activeIdx_ = 0;
    bool scanning_ = false;

    bool wantOpen_ = false;
    float currentAlpha_ = 0.0f;
    float targetAlpha_ = 0.0f;

    float scrollPx_ = 0.0f;
    float headerH_ = 42.0f;
    float rowH_ = 60.0f;
    int hoverRow_ = -1;
    bool hoverClose_ = false;
    RECT rcClose_{};

    // Virtualized Native Shell Thumbnail Cache (LRU capped at 80 items)
    struct CachedThumb {
        ID2D1Bitmap* bmp = nullptr;
        int w = 0;
        int h = 0;
        bool failed = false;
    };
    std::unordered_map<std::wstring, CachedThumb> thumbCache_;
    std::unordered_map<std::wstring, bool> thumbQueued_;
    std::deque<std::wstring> thumbLruOrder_;

    std::thread thumbThread_;
    std::mutex thumbMtx_;
    std::condition_variable thumbCv_;
    std::deque<std::wstring> thumbReqQueue_;
    std::deque<RawThumbPixels> thumbDoneQueue_;
    std::atomic<bool> thumbWorkerStop_{ false };
    bool thumbWorkerStarted_ = false;

    void startThumbWorkerIfNeeded() {
        if (thumbWorkerStarted_) return;
        thumbWorkerStarted_ = true;
        thumbWorkerStop_ = false;
        thumbThread_ = std::thread([this]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

            while (!thumbWorkerStop_.load()) {
                std::wstring reqPath;
                {
                    std::unique_lock<std::mutex> lk(thumbMtx_);
                    thumbCv_.wait(lk, [this]() {
                        return thumbWorkerStop_.load() || !thumbReqQueue_.empty();
                    });
                    if (thumbWorkerStop_.load()) break;
                    reqPath = std::move(thumbReqQueue_.front());
                    thumbReqQueue_.pop_front();
                }

                RawThumbPixels out;
                out.path = reqPath;
                extractExplorerCachedThumbnail(reqPath, out);

                {
                    std::lock_guard<std::mutex> lk(thumbMtx_);
                    thumbDoneQueue_.push_back(std::move(out));
                }
                if (hwnd && IsWindow(hwnd)) {
                    PostMessageW(hwnd, WM_LAZY_THUMB_READY, 0, 0);
                }
            }

            CoUninitialize();
        });
    }

    void stopThumbWorker() {
        if (!thumbWorkerStarted_) return;
        thumbWorkerStop_ = true;
        thumbCv_.notify_all();
        if (thumbThread_.joinable()) thumbThread_.join();
        thumbWorkerStarted_ = false;
    }

    // Directly reuses Windows Explorer's system thumbnail cache (thumbcache_*.db)!
    static void extractExplorerCachedThumbnail(const std::wstring& filePath, RawThumbPixels& out) {
        IShellItemImageFactory* factory = nullptr;
        HRESULT hr = SHCreateItemFromParsingName(filePath.c_str(), nullptr, IID_PPV_ARGS(&factory));
        if (FAILED(hr) || !factory) return;

        SIZE targetSz = { 160, 90 };
        HBITMAP hbmp = nullptr;

        // 1st Try: SIIGBF_INCACHEONLY | SIIGBF_THUMBNAILONLY (<0.4ms pure Windows Explorer cache hit, 0 decode!)
        hr = factory->GetImage(targetSz, SIIGBF_INCACHEONLY | SIIGBF_THUMBNAILONLY, &hbmp);
        if (FAILED(hr) || !hbmp) {
            // 2nd Fallback: Ask Windows Shell Thumbnail Provider (populates shared Explorer cache too)
            hr = factory->GetImage(targetSz, SIIGBF_RESIZETOFIT | SIIGBF_THUMBNAILONLY, &hbmp);
        }
        factory->Release();

        if (FAILED(hr) || !hbmp) return;

        BITMAP bm{};
        if (GetObjectW(hbmp, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
            int w = bm.bmWidth;
            int h = bm.bmHeight;
            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h; // top-down
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            std::vector<uint32_t> pixels(static_cast<size_t>(w) * h);
            HDC hdc = GetDC(nullptr);
            int lines = GetDIBits(hdc, hbmp, 0, h, pixels.data(), &bmi, DIB_RGB_COLORS);
            ReleaseDC(nullptr, hdc);

            if (lines == h) {
                // Ensure opaque/valid premultiplied alpha (many video HBITMAPs from Shell have alpha byte = 0)
                bool anyNonZeroAlpha = false;
                for (uint32_t px : pixels) {
                    if ((px >> 24) != 0) { anyNonZeroAlpha = true; break; }
                }
                for (uint32_t& px : pixels) {
                    uint8_t b = px & 0xFF;
                    uint8_t g = (px >> 8) & 0xFF;
                    uint8_t r = (px >> 16) & 0xFF;
                    uint8_t a = anyNonZeroAlpha ? ((px >> 24) & 0xFF) : 255;
                    if (a < 255) {
                        r = static_cast<uint8_t>((r * a + 127) / 255);
                        g = static_cast<uint8_t>((g * a + 127) / 255);
                        b = static_cast<uint8_t>((b * a + 127) / 255);
                    }
                    px = (static_cast<uint32_t>(a) << 24) |
                         (static_cast<uint32_t>(r) << 16) |
                         (static_cast<uint32_t>(g) << 8)  | b;
                }
                out.w = w;
                out.h = h;
                out.bgraPremul = std::move(pixels);
            }
        }
        DeleteObject(hbmp);
    }

    void requestThumbIfNeeded(const std::wstring& path) {
        if (path.empty()) return;
        if (thumbCache_.find(path) != thumbCache_.end()) return;
        if (thumbQueued_.find(path) != thumbQueued_.end()) return;

        startThumbWorkerIfNeeded();
        thumbQueued_[path] = true;
        {
            std::lock_guard<std::mutex> lk(thumbMtx_);
            // Push front so currently scrolled-to visible items load first!
            thumbReqQueue_.push_front(path);
            while (thumbReqQueue_.size() > 24) {
                thumbQueued_.erase(thumbReqQueue_.back());
                thumbReqQueue_.pop_back();
            }
        }
        thumbCv_.notify_one();
    }

    void consumeReadyThumbnails() {
        if (!dcTarget_) return;
        std::deque<RawThumbPixels> ready;
        {
            std::lock_guard<std::mutex> lk(thumbMtx_);
            ready.swap(thumbDoneQueue_);
        }
        if (ready.empty()) return;

        for (auto& item : ready) {
            if (!thumbQueued_.erase(item.path)) continue;
            if (thumbCache_.find(item.path) != thumbCache_.end()) continue;

            // Evict oldest if cache exceeds 80 thumbnails
            while (thumbLruOrder_.size() >= 80) {
                std::wstring oldKey = thumbLruOrder_.front();
                thumbLruOrder_.pop_front();
                auto it = thumbCache_.find(oldKey);
                if (it != thumbCache_.end()) {
                    if (it->second.bmp) it->second.bmp->Release();
                    thumbCache_.erase(it);
                }
            }

            CachedThumb ct{};
            if (item.w > 0 && item.h > 0 && !item.bgraPremul.empty()) {
                D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                    96.0f, 96.0f);
                ID2D1Bitmap* bmp = nullptr;
                if (SUCCEEDED(dcTarget_->CreateBitmap(
                        D2D1::SizeU(item.w, item.h),
                        item.bgraPremul.data(),
                        item.w * 4, &bp, &bmp))) {
                    ct.bmp = bmp;
                    ct.w = item.w;
                    ct.h = item.h;
                } else {
                    ct.failed = true;
                }
            } else {
                ct.failed = true;
            }
            thumbCache_[item.path] = ct;
            thumbLruOrder_.push_back(item.path);
        }

        if (wantOpen_ || currentAlpha_ > 0.02f) {
            repositionAndRender();
        }
    }

    void clearThumbBitmaps() {
        for (auto& kv : thumbCache_) {
            if (kv.second.bmp) kv.second.bmp->Release();
        }
        thumbCache_.clear();
        thumbQueued_.clear();
        thumbLruOrder_.clear();
    }

    void syncData(const std::vector<std::wstring>& files, int activeIndex, bool scanning, bool scrollToActive) {
        scanning_ = scanning;
        activeIdx_ = activeIndex;
        paths_ = files;
        titles_.resize(files.size());
        for (size_t i = 0; i < files.size(); ++i) {
            titles_[i] = std::filesystem::path(files[i]).filename().wstring();
        }
        if (scrollToActive && !titles_.empty() && ownerHwnd) {
            float s = GetDpiForWindow(ownerHwnd) / 96.0f;
            float rh = 60.0f * s;
            RECT rcOwner{};
            GetWindowRect(ownerHwnd, &rcOwner);
            float panelH = (std::min)(390.0f * s, (std::max)(180.0f * s, (rcOwner.bottom - rcOwner.top) - 138.0f * s));
            float viewH = (std::max)(80.0f, panelH - 42.0f * s - 10.0f * s);
            float targetY = activeIdx_ * rh - (viewH - rh) * 0.5f;
            float maxScroll = (std::max)(0.0f, static_cast<float>(titles_.size()) * rh - viewH);
            scrollPx_ = std::clamp(targetY, 0.0f, maxScroll);
        }
    }

    bool ensureCreated() {
        if (hwnd) return true;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_))) return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(&dwrite_)))) return false;

        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        if (FAILED(d2d_->CreateDCRenderTarget(&props, &dcTarget_))) return false;

        auto makeFont = [&](float pt, DWRITE_FONT_WEIGHT weight, IDWriteTextFormat** outFmt) {
            dwrite_->CreateTextFormat(L"Segoe UI Variable Text", nullptr, weight,
                                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, pt, L"zh-CN", outFmt);
            if (!*outFmt) {
                dwrite_->CreateTextFormat(L"Segoe UI", nullptr, weight,
                                          DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, pt, L"zh-CN", outFmt);
            }
            if (*outFmt) {
                (*outFmt)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                (*outFmt)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                DWRITE_TRIMMING trim = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                IDWriteInlineObject* ell = nullptr;
                dwrite_->CreateEllipsisTrimmingSign(*outFmt, &ell);
                (*outFmt)->SetTrimming(&trim, ell);
                if (ell) ell->Release();
            }
        };

        makeFont(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fontHeader_);
        makeFont(12.5f, DWRITE_FONT_WEIGHT_NORMAL, &fontItem_);
        makeFont(11.0f, DWRITE_FONT_WEIGHT_NORMAL, &fontIndex_);

        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = &LazyPlaylistDrawer::WndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ZeroPlayerLazyPlaylistDrawer";
        RegisterClassExW(&wc);

        hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            wc.lpszClassName, L"", WS_POPUP,
            0, 0, 480, 360,
            ownerHwnd, nullptr, hInst, this);
        return hwnd != nullptr;
    }

    void ensureDib(int w, int h) {
        if (memDc_ && dibW_ == w && dibH_ == h) return;
        freeDib();
        HDC sdc = GetDC(nullptr);
        memDc_ = CreateCompatibleDC(sdc);
        ReleaseDC(nullptr, sdc);
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        dib_ = CreateDIBSection(memDc_, &bmi, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
        oldBmp_ = static_cast<HBITMAP>(SelectObject(memDc_, dib_));
        dibW_ = w; dibH_ = h;
    }

    void freeDib() {
        if (memDc_) {
            if (oldBmp_) SelectObject(memDc_, oldBmp_);
            if (dib_) DeleteObject(dib_);
            DeleteDC(memDc_);
            memDc_ = nullptr; dib_ = nullptr; oldBmp_ = nullptr; dibBits_ = nullptr;
            dibW_ = dibH_ = 0;
        }
    }

    void onAnimTick() {
        float diff = targetAlpha_ - currentAlpha_;
        if (std::fabs(diff) < 0.025f) {
            currentAlpha_ = targetAlpha_;
            KillTimer(hwnd, TIMER_PANEL_ANIM);
            if (currentAlpha_ <= 0.01f) {
                ShowWindow(hwnd, SW_HIDE);
                return;
            }
        } else {
            currentAlpha_ += diff * 0.34f;
        }
        repositionAndRender();
    }

    void repositionAndRender() {
        if (!hwnd || !ownerHwnd || (!wantOpen_ && currentAlpha_ == 0.0f)) return;
        if (!IsWindowVisible(ownerHwnd) || IsIconic(ownerHwnd)) {
            hide(true);
            return;
        }

        RECT rcOwner{};
        GetWindowRect(ownerHwnd, &rcOwner);
        int ownerW = rcOwner.right - rcOwner.left;
        int ownerH = rcOwner.bottom - rcOwner.top;
        if (ownerW < 180 || ownerH < 150 || IsRectEmpty(&hudAnchorRect_)) { hide(true); return; }

        float s = GetDpiForWindow(ownerHwnd) / 96.0f;
        headerH_ = 42.0f * s;
        rowH_ = 60.0f * s;

        // Centered floating card right above the main HUD capsule (minimum mouse travel!)
        int w = (std::min)(static_cast<int>(500 * s), ownerW - static_cast<int>(36 * s));
        if (w < 125 * s) { hide(true); return; }

        int availAboveHud = (hudAnchorRect_.top > rcOwner.top + 80)
            ? (hudAnchorRect_.top - rcOwner.top - static_cast<int>(24 * s))
            : (ownerH - static_cast<int>(130 * s));
        int idealContentH = static_cast<int>(headerH_ + 12 * s + (std::max)((size_t)2, titles_.size()) * rowH_);
        int h = (std::min)(static_cast<int>(385 * s), (std::min)(availAboveHud, (std::max)(static_cast<int>(170 * s), idealContentH)));
        h = (std::max)(h, static_cast<int>(140 * s));

        int x = rcOwner.left + (ownerW - w) / 2;
        int baseBottom = (hudAnchorRect_.top > rcOwner.top + 80)
            ? (hudAnchorRect_.top - static_cast<int>(10 * s))
            : (rcOwner.bottom - static_cast<int>(112 * s));
        int y = baseBottom - h;

        float listViewH = (std::max)(40.0f, h - headerH_ - 8.0f * s);
        float totalContentH = static_cast<float>(titles_.size()) * rowH_;
        float maxScroll = (std::max)(0.0f, totalContentH - listViewH);
        scrollPx_ = std::clamp(scrollPx_, 0.0f, maxScroll);

        ensureDib(w, h);
        D2D1_COLOR_F accent = GetFluentDarkAccentColor();

        RECT rcBind = { 0, 0, w, h };
        dcTarget_->BindDC(memDc_, &rcBind);
        dcTarget_->SetDpi(96.0f, 96.0f);
        dcTarget_->BeginDraw();
        dcTarget_->Clear(D2D1::ColorF(0, 0, 0, 0.0f));

        ID2D1SolidColorBrush* br = nullptr;
        // Authentic Windows 11 WinUI 3 Flyout Surface (#242424, 8px radius, 8.5% white border)
        dcTarget_->CreateSolidColorBrush(D2D1::ColorF(0.145f, 0.145f, 0.145f, 0.95f), &br);

        D2D1_ROUNDED_RECT panel = D2D1::RoundedRect(
            D2D1::RectF(1.0f, 1.0f, w - 1.0f, h - 1.0f), 8.0f * s, 8.0f * s);
        dcTarget_->FillRoundedRectangle(panel, br);
        br->SetColor(D2D1::ColorF(1, 1, 1, 0.085f));
        dcTarget_->DrawRoundedRectangle(panel, br, 1.0f * s);

        // Header
        wchar_t hdrBuf[64];
        if (scanning_ && titles_.empty()) {
            swprintf_s(hdrBuf, L"正在读取目录...");
        } else {
            swprintf_s(hdrBuf, L"当前目录 (%d)", (int)titles_.size());
        }
        br->SetColor(D2D1::ColorF(1, 1, 1, 0.90f));
        if (fontHeader_) {
            dcTarget_->DrawTextW(hdrBuf, (UINT32)wcslen(hdrBuf), fontHeader_,
                D2D1::RectF(16.0f * s, 0, w - 48.0f * s, headerH_), br);
        }

        // Header close button
        float cbSz = 26.0f * s;
        rcClose_ = { (LONG)(w - 12*s - cbSz), (LONG)((headerH_ - cbSz)*0.5f),
                     (LONG)(w - 12*s), (LONG)((headerH_ + cbSz)*0.5f) };
        if (hoverClose_) {
            br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f));
            dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF((float)rcClose_.left, (float)rcClose_.top, (float)rcClose_.right, (float)rcClose_.bottom),
                4.5f * s, 4.5f * s), br);
        }
        br->SetColor(D2D1::ColorF(1, 1, 1, hoverClose_ ? 0.96f : 0.65f));
        {
            float cx = (rcClose_.left + rcClose_.right) * 0.5f;
            float cy = (rcClose_.top + rcClose_.bottom) * 0.5f;
            float r = 4.0f * s;
            dcTarget_->DrawLine(D2D1::Point2F(cx - r, cy - r), D2D1::Point2F(cx + r, cy + r), br, 1.3f * s);
            dcTarget_->DrawLine(D2D1::Point2F(cx + r, cy - r), D2D1::Point2F(cx - r, cy + r), br, 1.3f * s);
        }

        br->SetColor(D2D1::ColorF(1, 1, 1, 0.07f));
        dcTarget_->DrawLine(D2D1::Point2F(12.0f * s, headerH_), D2D1::Point2F(w - 12.0f * s, headerH_), br, 1.0f);

        // Clip to virtualized viewport
        D2D1_RECT_F clipRect = D2D1::RectF(5.0f * s, headerH_ + 3.0f * s, w - 5.0f * s, h - 5.0f * s);
        dcTarget_->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

        if (!titles_.empty()) {
            int firstIdx = (std::max)(0, static_cast<int>(std::floor(scrollPx_ / rowH_)));
            int lastIdx = (std::min)(static_cast<int>(titles_.size()) - 1,
                                     static_cast<int>(std::ceil((scrollPx_ + listViewH) / rowH_)));

            float thumbW = 80.0f * s;
            float thumbH = 45.0f * s;

            for (int i = firstIdx; i <= lastIdx; ++i) {
                float ry = headerH_ + 4.0f * s + i * rowH_ - scrollPx_;
                D2D1_RECT_F rItem = D2D1::RectF(8.0f * s, ry + 2.0f * s, w - 12.0f * s, ry + rowH_ - 2.0f * s);
                bool active = (i == activeIdx_);

                if (active) {
                    br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, i == hoverRow_ ? 0.10f : 0.075f));
                    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(rItem, 5.0f * s, 5.0f * s), br);
                    // WinUI 3 Left 3px Accent Selection Pill
                    br->SetColor(accent);
                    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(
                        D2D1::RectF(8.5f * s, ry + 16.0f * s, 11.5f * s, ry + rowH_ - 16.0f * s),
                        1.5f * s, 1.5f * s), br);
                } else if (i == hoverRow_) {
                    br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.055f));
                    dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(rItem, 5.0f * s, 5.0f * s), br);
                }

                // 16:9 Rounded Thumbnail Slot (4px Fluent corner radius)
                float tx = 16.0f * s;
                float ty = ry + (rowH_ - thumbH) * 0.5f;
                D2D1_ROUNDED_RECT thumbRR = D2D1::RoundedRect(
                    D2D1::RectF(tx, ty, tx + thumbW, ty + thumbH), 4.0f * s, 4.0f * s);

                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.05f));
                dcTarget_->FillRoundedRectangle(thumbRR, br);

                if (i < static_cast<int>(paths_.size())) {
                    const std::wstring& pth = paths_[i];
                    auto it = thumbCache_.find(pth);
                    if (it == thumbCache_.end()) {
                        requestThumbIfNeeded(pth);
                    } else if (it->second.bmp && it->second.w > 0 && it->second.h > 0) {
                        ID2D1BitmapBrush* bmpBrush = nullptr;
                        D2D1_BITMAP_BRUSH_PROPERTIES bbp = D2D1::BitmapBrushProperties(
                            D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                            D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                        if (SUCCEEDED(dcTarget_->CreateBitmapBrush(it->second.bmp, bbp, &bmpBrush))) {
                            float scaleX = thumbW / static_cast<float>(it->second.w);
                            float scaleY = thumbH / static_cast<float>(it->second.h);
                            float sc = (it->second.w >= it->second.h)
                                ? (std::max)(scaleX, scaleY)
                                : (std::min)(scaleX, scaleY);
                            float drawW = it->second.w * sc;
                            float drawH = it->second.h * sc;
                            float offX = tx + (thumbW - drawW) * 0.5f;
                            float offY = ty + (thumbH - drawH) * 0.5f;
                            bmpBrush->SetTransform(
                                D2D1::Matrix3x2F::Scale(sc, sc) *
                                D2D1::Matrix3x2F::Translation(offX, offY));
                            dcTarget_->FillRoundedRectangle(thumbRR, bmpBrush);
                            bmpBrush->Release();
                        }
                    }
                }

                // Clean Native Filename + Subtle Secondary Metadata Line
                float textL = tx + thumbW + 12.0f * s;
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, active ? 0.98f : 0.88f));
                if (fontItem_) {
                    dcTarget_->DrawTextW(titles_[i].c_str(), (UINT32)titles_[i].size(), fontItem_,
                        D2D1::RectF(textL, ty + 2.0f * s, w - 18.0f * s, ty + 25.0f * s), br);
                }

                wchar_t subBuf[48];
                if (active) swprintf_s(subBuf, L"第 %d 项  ·  当前打开", i + 1);
                else swprintf_s(subBuf, L"第 %d 项", i + 1);
                br->SetColor(active ? accent : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.42f));
                if (fontIndex_) {
                    dcTarget_->DrawTextW(subBuf, (UINT32)wcslen(subBuf), fontIndex_,
                        D2D1::RectF(textL, ty + 25.0f * s, w - 18.0f * s, ty + thumbH), br);
                }
            }
        }

        dcTarget_->PopAxisAlignedClip();

        // Minimalist scrollbar
        if (totalContentH > listViewH + 2.0f) {
            float trackTop = headerH_ + 6.0f * s;
            float trackH = listViewH - 8.0f * s;
            float thumbH = (std::max)(24.0f * s, trackH * (listViewH / totalContentH));
            float thumbY = trackTop + (scrollPx_ / maxScroll) * (trackH - thumbH);
            br->SetColor(D2D1::ColorF(1, 1, 1, 0.25f));
            dcTarget_->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(w - 7.0f * s, thumbY, w - 4.0f * s, thumbY + thumbH),
                1.5f * s, 1.5f * s), br);
        }

        br->Release();
        dcTarget_->EndDraw();

        BYTE alphaByte = static_cast<BYTE>(std::clamp(currentAlpha_ * 255.0f, 0.0f, 255.0f));
        SIZE szWnd = { w, h };
        POINT ptDst = { x, y };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, alphaByte, AC_SRC_ALPHA };

        PresentOverlay(hwnd, ptDst, szWnd, memDc_, bf);
    }

    int hitTestRow(POINT pt) const {
        if (pt.y <= headerH_) return -1;
        float relY = (pt.y - headerH_ - 4.0f) + scrollPx_;
        if (relY < 0) return -1;
        int idx = static_cast<int>(relY / rowH_);
        if (idx < 0 || idx >= static_cast<int>(titles_.size())) return -1;
        return idx;
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<LazyPlaylistDrawer*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<LazyPlaylistDrawer*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return TRUE;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_NCHITTEST:
            if (!self->wantOpen_) return HTTRANSPARENT;
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_TIMER:
            if (wParam == TIMER_PANEL_ANIM) self->onAnimTick();
            return 0;

        case WM_LAZY_THUMB_READY:
            self->consumeReadyThumbnails();
            return 0;

        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            bool onClose = PtInRect(&self->rcClose_, pt) != FALSE;
            int row = onClose ? -1 : self->hitTestRow(pt);
            if (onClose != self->hoverClose_ || row != self->hoverRow_) {
                self->hoverClose_ = onClose;
                self->hoverRow_ = row;
                self->repositionAndRender();
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            if (self->hoverClose_ || self->hoverRow_ != -1) {
                self->hoverClose_ = false;
                self->hoverRow_ = -1;
                self->repositionAndRender();
            }
            return 0;

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            self->scrollPx_ -= (delta / 120.0f) * (self->rowH_ * 2.4f);
            self->repositionAndRender();
            return 0;
        }

        case WM_LBUTTONDOWN: {
            if (!self->wantOpen_) return 0;
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (PtInRect(&self->rcClose_, pt)) {
                self->hide(false);
                return 0;
            }
            int row = self->hitTestRow(pt);
            if (row >= 0 && row < static_cast<int>(self->titles_.size())) {
                self->activeIdx_ = row;
                if (self->onSelectIndex) self->onSelectIndex(row, self->userData);
                self->hide(false); // Smoothly fade away after picking an episode!
            }
            return 0;
        }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};
