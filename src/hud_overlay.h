#pragma once
#include "review_media.h"
#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite.h>
#include <stdint.h>
#include <string>
#include <cmath>
#include <algorithm>
#include "player_layout.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

// Commit pixels and screen position together before making a hidden surface visible.
inline bool PresentOverlay(HWND hwnd, POINT dst, SIZE size, HDC dc, BLENDFUNCTION blend) {
    POINT src{};
    if (!UpdateLayeredWindow(hwnd, nullptr, &dst, &size, dc, &src, 0, &blend, ULW_ALPHA))
        return false;
    if (!IsWindowVisible(hwnd))
        SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return true;
}

// Query Windows 11 system accent color (lightened for Fluent Dark Theme contrast)
inline D2D1_COLOR_F GetFluentDarkAccentColor() {
    DWORD abgr = 0;
    DWORD sz = sizeof(abgr);
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        if (RegQueryValueExW(hk, L"AccentColor", nullptr, nullptr, reinterpret_cast<LPBYTE>(&abgr), &sz) == ERROR_SUCCESS && abgr != 0) {
            RegCloseKey(hk);
            float r = (abgr & 0xFF) / 255.0f;
            float g = ((abgr >> 8) & 0xFF) / 255.0f;
            float b = ((abgr >> 16) & 0xFF) / 255.0f;
            // Blend 38% toward white to match WinUI 3 SystemAccentColorLight2 on dark surfaces
            r = r + (1.0f - r) * 0.38f;
            g = g + (1.0f - g) * 0.38f;
            b = b + (1.0f - b) * 0.38f;
            return D2D1::ColorF(r, g, b, 1.0f);
        }
        RegCloseKey(hk);
    }
    return D2D1::ColorF(0.376f, 0.804f, 1.0f, 1.0f); // Default Win11 #60CDFF
}

enum class HudAction {
    None = 0,
    TogglePlay,
    OpenClipEditor, SaveClip, ClipOptions, ClipLeft, ClipRight,
    PrevFile,
    NextFile,
    SeekRatio,
    CommitSeekRatio,
    StepSeek,
    ToggleMute,
    StepVolume,
    ToggleTopmost,
    MinimizeWindow,
    ToggleFullscreen,
    OpenFileDialog,
    CloseToStandby,
    ToggleSpeedPopup,
    StepSpeed,
    ResetSpeed,
    ResetImageZoom,
    TogglePlaylistDrawer
};

struct PlayerHudState {
    std::shared_ptr<const review::Chapters> chapters;
    bool playing = false;
    bool paused = false;
    bool hasFile = false;
    bool canClip = false;
    bool clipActive = false;
    double clipStart = 0, clipEnd = 0, clipMark = -1;
    uint64_t clipMediaId = 0;
    bool isStaticImage = false;
    bool isHdr = false;
    bool muted = false;
    bool fullscreen = false;
    bool topmost = false;
    bool tempSpeedBoost = false;
    bool tempRewindBoost = false;
    bool speedPopupOpen = false;
    bool playlistOpen = false;
    double positionSec = 0.0;
    double durationSec = 0.0;
    double volume = 100.0;
    double speed = 1.0;
    double rewindSpeed = 2.5;
    double imageZoomPct = 100.0;
    int64_t imageW = 0;
    int64_t imageH = 0;
    double lastOpenMs = 0.0;
    std::wstring title;
    std::wstring hwdecBadge = L"D3D11VA";
    int playlistIndex = 0;
    int playlistCount = 0;
};

// ============================================================================
// Always-On 2px Bottom Ambient Micro-Glow Progress Line
// ============================================================================
class BottomAmbientGlowBar {
public:
    HWND hwnd = nullptr;
    HWND ownerHwnd = nullptr;

    bool init(HINSTANCE hInst, HWND owner) {
        ownerHwnd = owner;
        accent_ = GetFluentDarkAccentColor();
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = hInst;
        wc.lpszClassName = L"ZeroPlayerAmbientGlowBar";
        RegisterClassExW(&wc);

        hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            wc.lpszClassName, L"", WS_POPUP,
            0, 0, 320, 2,
            owner, nullptr, hInst, nullptr);
        return hwnd != nullptr;
    }

    void syncAndRender(const PlayerHudState& state, float hudAlpha) {
        if (!hwnd || !ownerHwnd) return;
        if (!state.hasFile || state.isStaticImage || !IsWindowVisible(ownerHwnd) || IsIconic(ownerHwnd)) {
            hideImmediate();
            return;
        }

        RECT rcOwner{};
        GetWindowRect(ownerHwnd, &rcOwner);
        int ownerW = rcOwner.right - rcOwner.left;
        int ownerH = rcOwner.bottom - rcOwner.top;
        if (ownerW < 120 || ownerH < 80) return;

        float s = GetDpiForWindow(ownerHwnd) / 96.0f;
        int inset = state.fullscreen ? 0 : static_cast<int>(7 * s);
        int barW = (std::max)(32, ownerW - inset * 2);
        int barH = (std::max)(2, static_cast<int>(std::round(2.0f * s)));
        int barX = rcOwner.left + inset;
        int barY = rcOwner.bottom - barH;

        double ratio = (state.durationSec > 0.05)
            ? std::clamp(state.positionSec / state.durationSec, 0.0, 1.0)
            : 0.0;
        int fillSub256 = static_cast<int>(std::lround(ratio * barW * 256.0));

        float fadeFactor = std::clamp(1.0f - hudAlpha * 0.85f, 0.08f, 1.0f);
        BYTE masterAlpha = static_cast<BYTE>(std::round(fadeFactor * 255.0f));

        bool geomChanged = (barX != lastX_ || barY != lastY_ || barW != lastW_ || barH != lastH_);
        bool contentChanged = (std::abs(fillSub256 - lastFillSub256_) >= 8 ||
                               std::abs((int)masterAlpha - (int)lastAlpha_) >= 4);
        if (!geomChanged && !contentChanged && IsWindowVisible(hwnd)) {
            return;
        }

        ensureDib(barW, barH);
        if (dibBits_) {
            const int fullPx = fillSub256 >> 8;
            const int frac = fillSub256 & 0xFF;

            auto makePremul = [&](uint8_t aFill) -> uint32_t {
                uint8_t r = static_cast<uint8_t>(accent_.r * aFill);
                uint8_t g = static_cast<uint8_t>(accent_.g * aFill);
                uint8_t b = static_cast<uint8_t>(accent_.b * aFill);
                return (uint32_t(aFill) << 24) | (uint32_t(r) << 16) | (uint32_t(g) << 8) | b;
            };

            const uint32_t pxFill  = makePremul(86);
            const uint32_t pxTrack = (9u << 24) | (9u << 16) | (9u << 8) | 9u;
            // 256-level sub-pixel anti-aliased leading edge between pxTrack (alpha 9) and pxFill (alpha 86)
            const uint8_t edgeA = static_cast<uint8_t>(9 + ((86 - 9) * frac) / 255);
            const uint32_t pxEdge = (frac > 4) ? makePremul(edgeA) : pxTrack;

            uint32_t* dst = static_cast<uint32_t*>(dibBits_);
            for (int row = 0; row < barH; ++row) {
                uint32_t* line = dst + row * barW;
                for (int x = 0; x < barW; ++x) {
                    if (x < fullPx) line[x] = pxFill;
                    else if (x == fullPx) line[x] = pxEdge;
                    else line[x] = pxTrack;
                }
            }
        }

        SIZE szWnd = { barW, barH };
        POINT ptDst = { barX, barY };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, masterAlpha, AC_SRC_ALPHA };

        if (!PresentOverlay(hwnd, ptDst, szWnd, memDc_, bf)) return;

        lastX_ = barX; lastY_ = barY; lastW_ = barW; lastH_ = barH;
        lastFillSub256_ = fillSub256; lastAlpha_ = masterAlpha;
    }

    void hideImmediate() {
        lastFillSub256_ = -999;
        if (hwnd && IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
    }

    void shutdown() {
        hideImmediate();
        freeDib();
        if (hwnd) { DestroyWindow(hwnd); hwnd = nullptr; }
    }

private:
    D2D1_COLOR_F accent_{};
    HDC memDc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HBITMAP oldBmp_ = nullptr;
    void* dibBits_ = nullptr;
    int dibW_ = 0, dibH_ = 0;
    int lastX_ = 0, lastY_ = 0, lastW_ = 0, lastH_ = 0, lastFillSub256_ = -999;
    BYTE lastAlpha_ = 0;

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
};

// ============================================================================
// Single Shared Click-Through Left/Right Edge Chevron Indicator for Image Mode
// Hit-testing is handled directly by MainWndProc over the full 14% left/right
// edge strip — 0 multi-window lag, huge Fitts's Law blind-click zone!
// ============================================================================
class ImageEdgeChevronIndicator {
public:
    HWND hwnd = nullptr;
    HWND ownerHwnd = nullptr;

    bool init(HINSTANCE hInst, HWND owner) {
        ownerHwnd = owner;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_))) return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(&dwrite_)))) return false;

        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        if (FAILED(d2d_->CreateDCRenderTarget(&props, &dcTarget_))) return false;

        dwrite_->CreateTextFormat(L"Segoe Fluent Icons", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 16.0f, L"en-US", &fontIcon_);
        if (!fontIcon_) {
            dwrite_->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 16.0f, L"en-US", &fontIcon_);
        }
        if (fontIcon_) {
            fontIcon_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fontIcon_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }

        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = hInst;
        wc.lpszClassName = L"ZeroPlayerEdgeChevron";
        RegisterClassExW(&wc);

        hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            wc.lpszClassName, L"", WS_POPUP,
            0, 0, 38, 64,
            owner, nullptr, hInst, nullptr);
        return hwnd != nullptr;
    }

    // side: -1 = left edge (<), +1 = right edge (>), 0 = hidden
    void syncAndRender(int side) {
        if (!hwnd || !ownerHwnd) return;
        if (side != 0) activeSide_ = side;
        targetAlpha_ = (side != 0) ? 1.0f : 0.0f;

        float diff = targetAlpha_ - currentAlpha_;
        if (std::fabs(diff) < 0.025f) currentAlpha_ = targetAlpha_;
        else currentAlpha_ += diff * 0.36f;

        if (currentAlpha_ <= 0.01f) {
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            return;
        }

        RECT rcOwner{};
        GetWindowRect(ownerHwnd, &rcOwner);
        int ownerW = rcOwner.right - rcOwner.left;
        int ownerH = rcOwner.bottom - rcOwner.top;
        if (ownerW < 180 || ownerH < 120) return;

        float s = GetDpiForWindow(ownerHwnd) / 96.0f;
        int w = static_cast<int>(36 * s);
        int h = static_cast<int>(64 * s);
        int margin = static_cast<int>(14 * s);

        int x = (activeSide_ < 0) ? (rcOwner.left + margin) : (rcOwner.right - w - margin);
        int y = rcOwner.top + (ownerH - h) / 2;

        ensureDib(w, h);
        RECT rcBind = { 0, 0, w, h };
        dcTarget_->BindDC(memDc_, &rcBind);
        dcTarget_->SetDpi(96.0f, 96.0f);
        dcTarget_->BeginDraw();
        dcTarget_->Clear(D2D1::ColorF(0, 0, 0, 0.0f));

        ID2D1SolidColorBrush* br = nullptr;
        // Authentic Win11 Fluent Acrylic Dark #242424 + 8% white stroke + 6px corner radius
        dcTarget_->CreateSolidColorBrush(D2D1::ColorF(0.141f, 0.141f, 0.141f, 0.88f), &br);
        D2D1_ROUNDED_RECT box = D2D1::RoundedRect(
            D2D1::RectF(1.0f, 1.0f, w - 1.0f, h - 1.0f), 6.0f * s, 6.0f * s);
        dcTarget_->FillRoundedRectangle(box, br);
        br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.09f));
        dcTarget_->DrawRoundedRectangle(box, br, 1.0f * s);

        const wchar_t* glyph = (activeSide_ < 0) ? L"\xE76B" : L"\xE76C";
        br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.92f));
        if (fontIcon_) {
            dcTarget_->DrawTextW(glyph, 1, fontIcon_, D2D1::RectF(0, 0, (float)w, (float)h), br);
        }

        br->Release();
        dcTarget_->EndDraw();

        BYTE alphaByte = static_cast<BYTE>(std::clamp(currentAlpha_ * 255.0f, 1.0f, 255.0f));
        SIZE szWnd = { w, h };
        POINT ptDst = { x, y };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, alphaByte, AC_SRC_ALPHA };

        PresentOverlay(hwnd, ptDst, szWnd, memDc_, bf);
    }

    void hideImmediate() {
        currentAlpha_ = 0.0f;
        targetAlpha_ = 0.0f;
        if (hwnd && IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
    }

    void shutdown() {
        hideImmediate();
        if (memDc_) {
            if (oldBmp_) SelectObject(memDc_, oldBmp_);
            if (dib_) DeleteObject(dib_);
            DeleteDC(memDc_);
            memDc_ = nullptr; dib_ = nullptr; oldBmp_ = nullptr;
        }
        if (fontIcon_) { fontIcon_->Release(); fontIcon_ = nullptr; }
        if (dcTarget_) { dcTarget_->Release(); dcTarget_ = nullptr; }
        if (dwrite_) { dwrite_->Release(); dwrite_ = nullptr; }
        if (d2d_) { d2d_->Release(); d2d_ = nullptr; }
        if (hwnd) { DestroyWindow(hwnd); hwnd = nullptr; }
    }

private:
    ID2D1Factory* d2d_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    ID2D1DCRenderTarget* dcTarget_ = nullptr;
    IDWriteTextFormat* fontIcon_ = nullptr;

    HDC memDc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HBITMAP oldBmp_ = nullptr;
    void* dibBits_ = nullptr;
    int dibW_ = 0, dibH_ = 0;

    int activeSide_ = 1;
    float currentAlpha_ = 0.0f;
    float targetAlpha_ = 0.0f;

    void ensureDib(int w, int h) {
        if (memDc_ && dibW_ == w && dibH_ == h) return;
        if (memDc_) {
            if (oldBmp_) SelectObject(memDc_, oldBmp_);
            if (dib_) DeleteObject(dib_);
            DeleteDC(memDc_);
        }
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
};

// ============================================================================
// Authentic Native Windows 11 Fluent Floating Media Bar
// - Segoe Fluent Icons + Segoe UI Variable Text
// - #242424 Neutral Dark Acrylic palette, 8px flyout radius, 5px button radius
// - Windows System Accent slider & active indicators
// ============================================================================
class FloatingHudOverlay {
public:
    HWND hwnd = nullptr;
    HWND ownerHwnd = nullptr;
    void (*onAction)(HudAction action, double value, void* user) = nullptr;
    void* userData = nullptr;

    float currentAlpha = 0.0f;
    float targetAlpha = 0.0f;
    bool draggingSeek = false;
    // 0:prev, 1:play, 2:next, 3:mute, 4:fs, 5:close, 6:seekbar, 7:speed, 8:playlist, 9:pin, 10:min
    int hoverButton = -1;
    float hoverSeekRatio = 0.0f;

    bool init(HINSTANCE hInst, HWND owner) {
        ownerHwnd = owner;
        accent_ = GetFluentDarkAccentColor();

        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory_)))
            return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                       reinterpret_cast<IUnknown**>(&dwriteFactory_))))
            return false;

        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT);

        if (FAILED(d2dFactory_->CreateDCRenderTarget(&props, &dcTarget_)))
            return false;

        // Native Segoe UI Variable Text
        auto makeSegoe = [&](float pt, DWRITE_FONT_WEIGHT weight, IDWriteTextFormat** outFmt) {
            dwriteFactory_->CreateTextFormat(
                L"Segoe UI Variable Text", nullptr,
                weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                pt, L"zh-CN", outFmt);
            if (!*outFmt) {
                dwriteFactory_->CreateTextFormat(
                    L"Segoe UI", nullptr,
                    weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                    pt, L"zh-CN", outFmt);
            }
            if (*outFmt) {
                (*outFmt)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                (*outFmt)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        };

        makeSegoe(12.0f, DWRITE_FONT_WEIGHT_NORMAL, &fontText_);
        if (fontText_) {
            DWRITE_TRIMMING trim = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            IDWriteInlineObject* ellipsis = nullptr;
            dwriteFactory_->CreateEllipsisTrimmingSign(fontText_, &ellipsis);
            fontText_->SetTrimming(&trim, ellipsis);
            if (ellipsis) ellipsis->Release();
        }

        makeSegoe(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, &fontBtn_);
        if (fontBtn_) fontBtn_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);

        // Native Windows 11 Segoe Fluent Icons
        auto makeFluentIcon = [&](float pt, IDWriteTextFormat** outFmt) {
            dwriteFactory_->CreateTextFormat(
                L"Segoe Fluent Icons", nullptr,
                DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                pt, L"en-US", outFmt);
            if (!*outFmt) {
                dwriteFactory_->CreateTextFormat(
                    L"Segoe MDL2 Assets", nullptr,
                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                    pt, L"en-US", outFmt);
            }
            if (*outFmt) {
                (*outFmt)->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                (*outFmt)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        };

        makeFluentIcon(14.5f, &fontIcon_);
        makeFluentIcon(11.5f, &fontIconWin_); // Crisp 11.5pt for Win11 caption glyphs (—, □, ×, 📌)

        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc = &FloatingHudOverlay::WndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"ZeroPlayerHudOverlay";
        RegisterClassExW(&wc);

        hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            wc.lpszClassName, L"",
            WS_POPUP,
            0, 0, 660, 76,
            owner, nullptr, hInst, this);

        // Pre-warm glyphs so first wakeup has 0.00ms page fault
        if (hwnd) {
            PlayerHudState warmState;
            warmState.hasFile = true;
            warmState.title = L"ZeroPlayer 预热 选集 图集 1234567890";
            warmState.durationSec = 100.0;
            warmState.positionSec = 25.0;
            state_ = warmState;
            ensureDib(660, 74);
            renderD2D(660, 74, 1.0f);
            state_ = PlayerHudState{};
        }

        return hwnd != nullptr;
    }

    void shutdown() {
        freeDib();
        if (fontIconWin_) { fontIconWin_->Release(); fontIconWin_ = nullptr; }
        if (fontIcon_) { fontIcon_->Release(); fontIcon_ = nullptr; }
        if (fontBtn_) { fontBtn_->Release(); fontBtn_ = nullptr; }
        if (fontText_) { fontText_->Release(); fontText_ = nullptr; }
        if (dcTarget_) { dcTarget_->Release(); dcTarget_ = nullptr; }
        if (dwriteFactory_) { dwriteFactory_->Release(); dwriteFactory_ = nullptr; }
        if (d2dFactory_) { d2dFactory_->Release(); d2dFactory_ = nullptr; }
    }

    RECT getHudScreenRect() const {
        RECT owner{};
        if (!ownerHwnd || !GetWindowRect(ownerHwnd, &owner)) return {};
        float scale = GetDpiForWindow(ownerHwnd) / 96.0f;
        int ownerW = owner.right - owner.left;
        // Dynamically widen video seekbar on large/fullscreen windows (up to 1080 DIPs) for 60% finer scrub control!
        int desiredVideoW = std::clamp(static_cast<int>(ownerW * 0.64f),
                                       static_cast<int>(680 * scale),
                                       static_cast<int>(1080 * scale));
        int targetW = state_.isStaticImage ? static_cast<int>(560 * scale) : desiredVideoW;
        int width = (std::min)(targetW, ownerW - static_cast<int>(24 * scale));
        const bool compact = player_layout::compactPlayback(state_.isStaticImage, state_.hasFile, state_.clipActive);
        int height = static_cast<int>((state_.isStaticImage ? 48 : compact ? 58 : 74) * scale);
        if (width < 54 * scale || owner.bottom - owner.top < height + 16 * scale) return {};
        LONG x = owner.left + (ownerW - width) / 2;
        LONG bottom = owner.bottom - static_cast<int>(16 * scale);
        RECT r{x, bottom - height, x + width, bottom};
        return r;
    }

    RECT getSpeedButtonScreenRect() const {
        RECT r = rcSpeed_;
        if (hwnd) {
            RECT wrc{};
            GetWindowRect(hwnd, &wrc);
            OffsetRect(&r, wrc.left, wrc.top);
        }
        return r;
    }

    void notifyVolumeScrolled() {
        volumeRevealUntilTick_ = GetTickCount64() + 1100;
    }

    void syncPositionAndRender(const PlayerHudState& state, bool advanceFade = false) {
        if (!hwnd || !ownerHwnd) return;
        state_ = state;

        if (!IsWindowVisible(ownerHwnd) || IsIconic(ownerHwnd)) {
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            return;
        }

        if (advanceFade) {
            float diff = targetAlpha - currentAlpha;
            if (std::fabs(diff) < 0.018f) currentAlpha = targetAlpha;
            else currentAlpha += diff * (targetAlpha > currentAlpha ? 0.34f : 0.28f);
        }

        bool clickThrough = (currentAlpha <= 0.04f);
        if (clickThrough != isClickThrough_) {
            isClickThrough_ = clickThrough;
            LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (clickThrough) ex |= WS_EX_TRANSPARENT;
            else ex &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex);
        }

        if (currentAlpha == 0.0f) {
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            return;
        }

        RECT bounds = getHudScreenRect();
        if (IsRectEmpty(&bounds)) {
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
            return;
        }
        int hudW = bounds.right - bounds.left;
        int hudH = bounds.bottom - bounds.top;
        float scale = GetDpiForWindow(ownerHwnd) / 96.0f;

        BYTE alphaByte = static_cast<BYTE>(std::clamp(currentAlpha * 255.0f, 0.0f, 255.0f));
        ensureDib(hudW, hudH);
        renderD2D(hudW, hudH, scale);

        SIZE szWnd = { hudW, hudH };
        POINT ptDst = { bounds.left, bounds.top };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, alphaByte, AC_SRC_ALPHA };

        PresentOverlay(hwnd, ptDst, szWnd, memDc_, bf);
    }

    void hideImmediate() {
        currentAlpha = 0.0f;
        targetAlpha = 0.0f;
        isClickThrough_ = true;
        if (hwnd) {
            LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TRANSPARENT);
            if (IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_HIDE);
        }
    }

private:
    bool isClickThrough_ = true;
    ULONGLONG volumeRevealUntilTick_ = 0;
    D2D1_COLOR_F accent_{};

    ID2D1Factory* d2dFactory_ = nullptr;
    IDWriteFactory* dwriteFactory_ = nullptr;
    ID2D1DCRenderTarget* dcTarget_ = nullptr;
    IDWriteTextFormat* fontText_ = nullptr;
    IDWriteTextFormat* fontBtn_ = nullptr;
    IDWriteTextFormat* fontIcon_ = nullptr;
    IDWriteTextFormat* fontIconWin_ = nullptr;

    HDC memDc_ = nullptr;
    HBITMAP dib_ = nullptr;
    HBITMAP oldBmp_ = nullptr;
    void* dibBits_ = nullptr;
    int dibW_ = 0;
    int dibH_ = 0;

    PlayerHudState state_;

    RECT rcSeek_{};
    RECT rcPrev_{};
    RECT rcPlay_{};
    RECT rcNext_{};
    RECT rcSpeed_{};
    RECT rcPlaylist_{};
    RECT rcClip_{}, rcSave_{}, rcClipOptions_{}, rcMore_{};
    int draggedEdge_ = 0;
    uint64_t draggedMedia_ = 0;
    RECT rcMute_{};
    RECT rcPin_{};
    RECT rcMin_{};
    RECT rcFs_{};
    RECT rcClose_{};

    void ensureDib(int w, int h) {
        if (memDc_ && dibW_ == w && dibH_ == h) return;
        freeDib();
        HDC screenDc = GetDC(nullptr);
        memDc_ = CreateCompatibleDC(screenDc);
        ReleaseDC(nullptr, screenDc);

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

    static std::wstring formatTime(double sec, bool showTenths = false) {
        if (sec < 0 || std::isnan(sec)) sec = 0;
        if (showTenths) {
            int totalTenths = static_cast<int>(std::llround(sec * 10.0));
            int tenths = totalTenths % 10;
            int totalSec = totalTenths / 10;
            int h = totalSec / 3600;
            int m = (totalSec % 3600) / 60;
            int s = totalSec % 60;
            wchar_t buf[36];
            if (h > 0) swprintf_s(buf, L"%d:%02d:%02d.%d", h, m, s, tenths);
            else swprintf_s(buf, L"%d:%02d.%d", m, s, tenths);
            return buf;
        }
        int total = static_cast<int>(sec + 0.5);
        int h = total / 3600;
        int m = (total % 3600) / 60;
        int s = total % 60;
        wchar_t buf[32];
        if (h > 0) swprintf_s(buf, L"%d:%02d:%02d", h, m, s);
        else swprintf_s(buf, L"%d:%02d", m, s);
        return buf;
    }

    const wchar_t* getVolumeGlyph() const {
        if (state_.muted || state_.volume < 0.5) return L"\xE74F";
        if (state_.volume < 34.0) return L"\xE993";
        if (state_.volume < 67.0) return L"\xE994";
        return L"\xE995";
    }

    void renderD2D(int w, int h, float s) {
        if (!dcTarget_ || !memDc_) return;
        RECT rcBind = { 0, 0, w, h };
        dcTarget_->BindDC(memDc_, &rcBind);
        dcTarget_->SetDpi(96.0f, 96.0f);

        dcTarget_->BeginDraw();
        dcTarget_->Clear(D2D1::ColorF(0, 0, 0, 0.0f));

        ID2D1SolidColorBrush* br = nullptr;
        const bool compact = player_layout::compactPlayback(state_.isStaticImage, state_.hasFile, state_.clipActive);
        dcTarget_->CreateSolidColorBrush(
            compact ? D2D1::ColorF(0.060f, 0.071f, 0.090f, 0.91f)
                    : D2D1::ColorF(0.141f, 0.141f, 0.141f, 0.93f), &br);
        if (!br) { dcTarget_->EndDraw(); return; }

        float radius = (compact ? 12.0f : 8.0f) * s;
        D2D1_ROUNDED_RECT surface = D2D1::RoundedRect(
            D2D1::RectF(1.0f, 1.0f, w - 1.0f, h - 1.0f), radius, radius);
        dcTarget_->FillRoundedRectangle(surface, br);

        br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.085f));
        dcTarget_->DrawRoundedRectangle(surface, br, 1.0f * s);

        float padX = 14.0f * s;

        auto drawFluentBtnBg = [&](const RECT& r, int id, bool toggled, bool isClose = false) {
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
                D2D1::RectF((float)r.left, (float)r.top, (float)r.right, (float)r.bottom),
                4.5f * s, 4.5f * s);
            if (isClose && hoverButton == id) {
                // Authentic Windows 11 Close Red (#C42B1C)
                br->SetColor(D2D1::ColorF(0.769f, 0.169f, 0.110f, 0.96f));
                dcTarget_->FillRoundedRectangle(rr, br);
            } else if (toggled) {
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, hoverButton == id ? 0.12f : 0.08f));
                dcTarget_->FillRoundedRectangle(rr, br);
            } else if (hoverButton == id) {
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.075f));
                dcTarget_->FillRoundedRectangle(rr, br);
            }
        };

        auto drawIconBtn = [&](const RECT& r, int id, const wchar_t* glyph, IDWriteTextFormat* fmt,
                               bool toggled = false, bool enabled = true, bool isClose = false) {
            drawFluentBtnBg(r, id, toggled, isClose);
            if (isClose && hoverButton == id) {
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
            } else if (toggled) {
                br->SetColor(accent_);
            } else {
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, enabled ? (hoverButton == id ? 0.98f : 0.84f) : 0.30f));
            }
            if (fmt) {
                dcTarget_->DrawTextW(glyph, 1, fmt,
                    D2D1::RectF((float)r.left, (float)r.top, (float)r.right, (float)r.bottom), br);
            }
        };

        // --- Upper Tier (Video Only): WinUI 3 Slider Seek Bar ---
        if (state_.isStaticImage) {
            rcSeek_ = { 0, 0, 0, 0 };
        } else {
            float seekY = (compact ? 11.0f : 17.0f) * s;
            float seekL = padX;
            float seekR = w - padX;
            const float seekTargetHalf = (compact ? 10.0f : 11.0f) * s;
            rcSeek_ = { (LONG)seekL, (LONG)(seekY - seekTargetHalf), (LONG)seekR, (LONG)(seekY + seekTargetHalf) };

            bool activeSeek = (hoverButton == 6 || draggingSeek);
            const float trackH = (activeSeek ? 4.0f : compact ? 2.0f : 3.0f) * s;

            D2D1_ROUNDED_RECT trackBg = D2D1::RoundedRect(
                D2D1::RectF(seekL, seekY - trackH * 0.5f, seekR, seekY + trackH * 0.5f),
                trackH * 0.5f, trackH * 0.5f);
            br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f));
            dcTarget_->FillRoundedRectangle(trackBg, br);

            double ratio = (state_.durationSec > 0.01)
                ? std::clamp(state_.positionSec / state_.durationSec, 0.0, 1.0)
                : 0.0;
            if (draggingSeek) ratio = hoverSeekRatio;

            float fillX = seekL + static_cast<float>(ratio) * (seekR - seekL);
            if (!state_.clipActive && fillX > seekL + 1.0f) {
                D2D1_ROUNDED_RECT trackFill = D2D1::RoundedRect(
                    D2D1::RectF(seekL, seekY - trackH * 0.5f, fillX, seekY + trackH * 0.5f),
                    trackH * 0.5f, trackH * 0.5f);
                br->SetColor(accent_);
                dcTarget_->FillRoundedRectangle(trackFill, br);
            }

            if (state_.chapters && state_.durationSec>0) {
                br->SetColor(D2D1::ColorF(1.f,1.f,1.f,.78f));
                float previous=seekL;
                for (const auto& chapter:*state_.chapters) {
                    float x=seekL+static_cast<float>(chapter.seconds/state_.durationSec)*(seekR-seekL);
                    if (x>=seekR) break;
                    if (x-previous<2*s) continue;
                    dcTarget_->DrawLine(D2D1::Point2F(x,seekY-3*s),D2D1::Point2F(x,seekY+3*s),br,s);
                    previous=x;
                }
            }
            if (state_.clipActive && state_.durationSec > 0) {
                auto pixel = [&](double t) { return seekL + static_cast<float>(t / state_.durationSec) * (seekR - seekL); };
                auto a = pixel(state_.clipStart), b = pixel(state_.clipEnd);
                br->SetColor(accent_);
                dcTarget_->FillRectangle(D2D1::RectF(a,seekY-2*s,b,seekY+2*s),br);
                for (auto x : {a,b}) dcTarget_->FillRectangle(D2D1::RectF(x-2*s,seekY-7*s,x+2*s,seekY+7*s),br);
                if (state_.clipMark >= 0) {
                    float x = pixel(state_.clipMark);
                    br->SetColor(D2D1::ColorF(1.f,.75f,.24f));
                    dcTarget_->FillRectangle(D2D1::RectF(x-2*s,seekY-8*s,x+2*s,seekY+8*s),br);
                }
                br->SetColor(D2D1::ColorF(1.f,1.f,1.f));
                dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fillX,seekY),3*s,3*s),br);
            }
            // Authentic WinUI 3 Slider double-ring thumb on hover/drag
            if (activeSeek) {
                br->SetColor(D2D1::ColorF(0.27f, 0.27f, 0.27f, 1.0f));
                dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fillX, seekY), 7.5f * s, 7.5f * s), br);
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.15f));
                dcTarget_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(fillX, seekY), 7.5f * s, 7.5f * s), br, 1.0f);
                br->SetColor(accent_);
                dcTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(fillX, seekY), 4.2f * s, 4.2f * s), br);
            }
        }

        // --- Main Control Row (Bottom Tier in Video Mode; Single Row in Photo Mode) ---
        float ctlH = 30.0f * s;
        float rowY = state_.isStaticImage ? (h - ctlH) * 0.5f : ((compact ? 22.0f : 38.0f) * s);
        float leftX = padX - 4.0f * s;
        wchar_t speedText[24];
        if (state_.isStaticImage) swprintf_s(speedText, L"%.0f%%", state_.imageZoomPct);
        else if (state_.tempRewindBoost) swprintf_s(speedText, L"\x00AB%.2gx", state_.rewindSpeed);
        else if (state_.tempSpeedBoost) swprintf_s(speedText, L"\x00BB%.2gx", state_.speed);
        else swprintf_s(speedText, L"%.2gx", state_.speed);
        const bool specialSpeed = state_.speedPopupOpen || state_.tempSpeedBoost || state_.tempRewindBoost ||
            std::fabs(state_.speed - 1.0) > 0.01;
        const float speedWidth = state_.isStaticImage ? 48.0f : compact && !specialSpeed ? 0.0f :
            wcslen(speedText) > 3 ? 52.0f : 36.0f;
        bool showVolume = !state_.muted && (hoverButton == 3 || GetTickCount64() < volumeRevealUntilTick_);
        auto layout = player_layout::arrangeToolbar(w / s, state_.isStaticImage,
            state_.playlistCount > 1, speedWidth, showVolume, state_.canClip, state_.clipActive, compact);
        auto rect = [&](player_layout::Slot slot) -> RECT {
            if (!slot.visible()) return {};
            return {static_cast<LONG>(std::lround(slot.left * s)), static_cast<LONG>(rowY),
                    static_cast<LONG>(std::lround(slot.right * s)), static_cast<LONG>(rowY + ctlH)};
        };

        rcClose_ = rect(layout.close);
        rcMore_ = rect(layout.more);
        rcFs_ = rect(layout.fullscreen);
        rcMin_ = rect(layout.minimize);
        rcPin_ = rect(layout.pin);
        rcSave_ = rect(layout.save);
        rcClipOptions_ = rcSave_;
        if (layout.save.visible()) {
            rcSave_.right -= static_cast<LONG>(21*s);
            rcClipOptions_.left = rcSave_.right;
            if (state_.paused) drawFluentBtnBg(rcSave_, 12, false);
            br->SetColor(D2D1::ColorF(1.f,1.f,1.f,state_.paused ? .95f : .38f));
            if (fontBtn_) dcTarget_->DrawTextW(L"导出",2,fontBtn_,
                D2D1::RectF((float)rcSave_.left,rowY,(float)rcSave_.right,rowY+ctlH),br);
            drawIconBtn(rcClipOptions_,13,L"\xE70D",fontIconWin_);
        }
        rcClip_ = rect(layout.clip);
        rcPlaylist_ = rect(layout.playlist);
        rcSpeed_ = rect(layout.speed);
        rcMute_ = rect(layout.volume);
        rcPrev_ = rect(layout.prev);
        rcPlay_ = rect(layout.play);
        rcNext_ = rect(layout.next);
        const float infoEnd = layout.infoEnd * s;

        if (layout.close.visible()) drawIconBtn(rcClose_, 5, L"\xE8BB", fontIconWin_, false, true, true);
        if (layout.fullscreen.visible()) drawIconBtn(rcFs_, 4, state_.fullscreen ? L"\xE73F" : L"\xE740", fontIconWin_, state_.fullscreen);
        if (layout.minimize.visible()) drawIconBtn(rcMin_, 10, L"\xE921", fontIconWin_);
        if (layout.pin.visible()) drawIconBtn(rcPin_, 9, L"\xE718", fontIconWin_, state_.topmost);
        if (layout.playlist.visible()) drawIconBtn(rcPlaylist_, 8, state_.isStaticImage ? L"\xE8B9" : L"\xE8FD",
                    fontIcon_, state_.playlistOpen, state_.hasFile);
        if (layout.more.visible()) drawIconBtn(rcMore_, 14, L"\xE712", fontIcon_);
        if (layout.clip.visible()) {
            drawFluentBtnBg(rcClip_, 11, state_.clipActive);
            br->SetColor(state_.clipActive ? accent_ : D2D1::ColorF(1, 1, 1, hoverButton == 11 ? .98f : .76f));
            const wchar_t* title = state_.clipActive ? L"退出裁剪" : L"裁剪";
            if (fontBtn_) dcTarget_->DrawTextW(title, (UINT32)wcslen(title), fontBtn_,
                D2D1::RectF((float)rcClip_.left, rowY, (float)rcClip_.right, rowY + ctlH), br);
        }
        if (layout.speed.visible()) {
            bool active = state_.isStaticImage ? std::fabs(state_.imageZoomPct - 100.0) > 1.0 : specialSpeed;
            drawFluentBtnBg(rcSpeed_, 7, active);
            br->SetColor(active ? accent_ : D2D1::ColorF(1, 1, 1, 0.82f));
            if (fontBtn_) dcTarget_->DrawTextW(speedText, (UINT32)wcslen(speedText), fontBtn_,
                D2D1::RectF((float)rcSpeed_.left, rowY, (float)rcSpeed_.right, rowY + ctlH), br);
        }
        if (layout.volume.visible()) {
            if (layout.volumeNumber) {
                wchar_t vBuf[16];
                swprintf_s(vBuf, L"%.0f%%", state_.volume);
                drawFluentBtnBg(rcMute_, 3, false);
                br->SetColor(D2D1::ColorF(1, 1, 1, 0.90f));
                if (fontIcon_) {
                    dcTarget_->DrawTextW(getVolumeGlyph(), 1, fontIcon_,
                        D2D1::RectF((float)rcMute_.left + 2*s, (float)rowY, (float)rcMute_.left + 26*s, (float)(rowY + ctlH)), br);
                }
                if (fontText_) {
                    dcTarget_->DrawTextW(vBuf, (UINT32)wcslen(vBuf), fontText_,
                        D2D1::RectF((float)rcMute_.left + 26*s, (float)rowY, (float)rcMute_.right, (float)(rowY + ctlH)), br);
                }
            } else {
                drawIconBtn(rcMute_, 3, getVolumeGlyph(), fontIcon_, state_.muted);
            }
        }

        if (state_.isStaticImage) {
            std::wstring photoInfo = state_.hasFile ? state_.title : L"打开文件...";
            if (state_.imageW > 0 && state_.imageH > 0) {
                wchar_t dimBuf[48];
                swprintf_s(dimBuf, L"  ·  %lld × %lld", state_.imageW, state_.imageH);
                photoInfo += dimBuf;
            }
            if (state_.playlistCount > 1) {
                wchar_t cntBuf[32];
                swprintf_s(cntBuf, L"  (%d/%d)", state_.playlistIndex + 1, state_.playlistCount);
                photoInfo += cntBuf;
            }
            br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.86f));
            if (fontText_ && infoEnd > padX + 30.0f * s) {
                dcTarget_->DrawTextW(photoInfo.c_str(), (UINT32)photoInfo.size(), fontText_,
                    D2D1::RectF(padX, rowY, infoEnd, rowY + ctlH), br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        } else {
            if (layout.prev.visible()) drawIconBtn(rcPrev_, 0, L"\xE892", fontIcon_);
            if (compact) {
                const auto button = D2D1::RoundedRect(
                    D2D1::RectF((float)rcPlay_.left, rowY, (float)rcPlay_.right, rowY + ctlH),
                    8.0f * s, 8.0f * s);
                br->SetColor(D2D1::ColorF(1, 1, 1, .09f));
                dcTarget_->FillRoundedRectangle(button, br);
            }
            drawIconBtn(rcPlay_, 1, (state_.hasFile && !state_.paused) ? L"\xE769" : L"\xE768", fontIcon_);
            if (layout.next.visible()) drawIconBtn(rcNext_, 2, L"\xE893", fontIcon_);

            if (!state_.hasFile) {
                std::wstring emptyHint = state_.title.empty() ? L"打开或拖入媒体文件" : state_.title;
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.72f));
                if (fontText_ && infoEnd > leftX + 30.0f * s) {
                    dcTarget_->DrawTextW(emptyHint.c_str(), (UINT32)emptyHint.size(), fontText_,
                        D2D1::RectF(leftX, rowY, infoEnd, rowY + ctlH), br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            } else {
                double shownPos = (hoverButton == 6 || draggingSeek)
                    ? hoverSeekRatio * state_.durationSec
                    : state_.positionSec;
                bool showTenths = (state_.durationSec > 0.0 && state_.durationSec < 60.0) || draggingSeek;
                std::wstring timeStr = formatTime(shownPos, showTenths) + L" / " + formatTime(state_.durationSec, showTenths);

                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, (hoverButton == 6 || draggingSeek) ? 0.96f : 0.78f));
                float timeW = (timeStr.size() * 6.5f + 8.0f) * s;
                if (fontText_ && infoEnd > leftX + 40.0f * s) {
                    dcTarget_->DrawTextW(timeStr.c_str(), (UINT32)timeStr.size(), fontText_,
                        D2D1::RectF(leftX, rowY, (std::min)(infoEnd, leftX + timeW), rowY + ctlH), br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
                leftX += timeW + 6.0f * s;

                if (fontText_ && state_.clipActive && infoEnd > leftX + (state_.paused ? 150.0f : 88.0f) * s) {
                    const wchar_t* help = state_.paused ? L"Q 剪前  ·  W 剪后  ·  E 标记" : L"暂停后可裁剪";
                    br->SetColor(D2D1::ColorF(1, 1, 1, .62f));
                    dcTarget_->DrawTextW(help, (UINT32)wcslen(help), fontText_,
                        D2D1::RectF(leftX, rowY, infoEnd, rowY + ctlH), br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }
        }

        br->Release();
        dcTarget_->EndDraw();
    }

    int hitTest(POINT pt) const {
        if (PtInRect(&rcClose_, pt)) return 5;
        if (PtInRect(&rcMore_, pt)) return 14;
        if (PtInRect(&rcFs_, pt)) return 4;
        if (PtInRect(&rcMin_, pt)) return 10;
        if (PtInRect(&rcPin_, pt)) return 9;
        if (!state_.isStaticImage && PtInRect(&rcSeek_, pt)) return 6;
        if (!state_.isStaticImage && PtInRect(&rcPlay_, pt)) return 1;
        if (!state_.isStaticImage && PtInRect(&rcPrev_, pt)) return 0;
        if (!state_.isStaticImage && PtInRect(&rcNext_, pt)) return 2;
        if (PtInRect(&rcSave_, pt)) return 12;
        if (PtInRect(&rcClipOptions_, pt)) return 13;
        if (PtInRect(&rcClip_, pt)) return 11;
        if (PtInRect(&rcSpeed_, pt)) return 7;
        if (PtInRect(&rcPlaylist_, pt)) return 8;
        if (!state_.isStaticImage && PtInRect(&rcMute_, pt)) return 3;
        return -1;
    }

    bool fineScrubLatch_ = false;
    float fineAnchorRatio_ = 0.0f;
    float fineAnchorRaw_ = 0.0f;

    float calcSeekRatio(int x, bool shiftFineDamping = false) {
        float w = static_cast<float>(rcSeek_.right - rcSeek_.left);
        if (w <= 1.0f) return 0.0f;
        float raw = std::clamp((x - rcSeek_.left) / w, 0.0f, 1.0f);
        if (!draggingSeek || !shiftFineDamping) {
            fineScrubLatch_ = false;
            return raw;
        }
        if (!fineScrubLatch_) {
            fineScrubLatch_ = true;
            fineAnchorRatio_ = hoverSeekRatio;
            fineAnchorRaw_ = raw;
        }
        // 5x fine-tune damping while holding Shift during seekbar drag!
        return std::clamp(fineAnchorRatio_ + (raw - fineAnchorRaw_) * 0.20f, 0.0f, 1.0f);
    }

    void fire(HudAction act, double val = 0.0) {
        if (onAction) onAction(act, val, userData);
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<FloatingHudOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<FloatingHudOverlay*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return TRUE;
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_MOUSEMOVE: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);

            if (self->draggedEdge_) {
                if (!self->state_.clipActive || !self->state_.paused || self->state_.clipMediaId != self->draggedMedia_) {
                    ReleaseCapture();
                    self->draggedEdge_ = 0;
                } else {
                    self->fire(self->draggedEdge_ == 1 ? HudAction::ClipLeft : HudAction::ClipRight, self->calcSeekRatio(pt.x));
                }
                return 0;
            }
            if (self->draggingSeek) {
                bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                self->hoverSeekRatio = self->calcSeekRatio(pt.x, shiftHeld);
                self->fire(HudAction::SeekRatio, self->hoverSeekRatio);
            } else {
                self->hoverButton = self->hitTest(pt);
                if (self->hoverButton == 6) {
                    self->hoverSeekRatio = self->calcSeekRatio(pt.x, false);
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (!self->draggingSeek) self->hoverButton = -1;
            return 0;

        case WM_MOUSEWHEEL: {
            if (GetKeyState(VK_MENU)<0 || (GET_KEYSTATE_WPARAM(wParam)&MK_CONTROL))
                return SendMessageW(self->ownerHwnd,msg,wParam,lParam);
            POINT ptLocal = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &ptLocal);
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (PtInRect(&self->rcSpeed_, ptLocal)) {
                self->fire(HudAction::StepSpeed, delta > 0 ? 0.25 : -0.25);
            } else if (!self->state_.isStaticImage && PtInRect(&self->rcSeek_, ptLocal)) {
                self->fire(HudAction::StepSeek, delta > 0 ? 1.0 : -1.0);
            } else {
                self->notifyVolumeScrolled();
                self->fire(HudAction::StepVolume, delta > 0 ? 5.0 : -5.0);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int hit = self->hitTest(pt);
            if (hit == 6 && self->state_.hasFile) {
                if (self->state_.clipActive && self->state_.paused && self->state_.durationSec > 0) {
                    float ratio = self->calcSeekRatio(pt.x);
                    double time = ratio * self->state_.durationSec;
                    double left = std::abs(time - self->state_.clipStart), right = std::abs(time - self->state_.clipEnd);
                    double pixels = std::min(left,right) / self->state_.durationSec * (self->rcSeek_.right-self->rcSeek_.left);
                    if (pixels <= 5.0 * GetDpiForWindow(hwnd)/96.0) {
                        self->draggedEdge_ = left <= right ? 1 : 2;
                        self->draggedMedia_ = self->state_.clipMediaId;
                        SetCapture(hwnd);
                        return 0;
                    }
                }
                self->draggingSeek = true;
                self->fineScrubLatch_ = false;
                SetCapture(hwnd);
                self->hoverSeekRatio = self->calcSeekRatio(pt.x, false);
                self->fire(HudAction::SeekRatio, self->hoverSeekRatio);
            } else if (hit == 1) {
                self->fire(self->state_.hasFile ? HudAction::TogglePlay : HudAction::OpenFileDialog);
            } else if (hit == 0) {
                self->fire(HudAction::PrevFile);
            } else if (hit == 2) {
                self->fire(HudAction::NextFile);
            } else if (hit == 12) {
                if (self->state_.paused) self->fire(HudAction::SaveClip);
            } else if (hit == 13) {
                self->fire(HudAction::ClipOptions);
            } else if (hit == 11) {
                self->fire(HudAction::OpenClipEditor);
            } else if (hit == 7) {
                self->fire(self->state_.isStaticImage ? HudAction::ResetImageZoom : HudAction::ToggleSpeedPopup);
            } else if (hit == 8 && self->state_.hasFile) {
                self->fire(HudAction::TogglePlaylistDrawer);
            } else if (hit == 3) {
                self->fire(HudAction::ToggleMute);
            } else if (hit == 9) {
                self->fire(HudAction::ToggleTopmost);
            } else if (hit == 14) {
                // Reuse the player's existing menu and commands, without loading a new UI component.
                POINT anchor{self->rcMore_.left, self->rcMore_.bottom};
                MapWindowPoints(hwnd, self->ownerHwnd, &anchor, 1);
                PostMessageW(self->ownerHwnd, WM_RBUTTONUP, 0, MAKELPARAM(anchor.x, anchor.y));
            } else if (hit == 10) {
                self->fire(HudAction::MinimizeWindow);
            } else if (hit == 4) {
                self->fire(HudAction::ToggleFullscreen);
            } else if (hit == 5) {
                self->fire(HudAction::CloseToStandby);
            } else if (!self->state_.hasFile) {
                self->fire(HudAction::OpenFileDialog);
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (PtInRect(&self->rcSpeed_, pt)) {
                self->fire(self->state_.isStaticImage ? HudAction::ResetImageZoom : HudAction::ResetSpeed);
                return 0;
            }
            MapWindowPoints(hwnd, self->ownerHwnd, &pt, 1);
            PostMessageW(self->ownerHwnd, WM_RBUTTONUP, 0, MAKELPARAM(pt.x, pt.y));
            return 0;
        }
        case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
            return SendMessageW(self->ownerHwnd,msg,wParam,lParam);
        case WM_CAPTURECHANGED:
            self->draggedEdge_ = 0;
            break;
        case WM_LBUTTONUP:
            if (self->draggedEdge_) { self->draggedEdge_ = 0; ReleaseCapture(); return 0; }
            if (self->draggingSeek) {
                self->draggingSeek = false;
                self->fineScrubLatch_ = false;
                ReleaseCapture();
                self->fire(HudAction::CommitSeekRatio, self->hoverSeekRatio);
            }
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};
