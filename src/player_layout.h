#pragma once
#include <algorithm>
#include <cmath>

// Widths are in DIPs. The transport always reserves equal space around Play.
namespace player_layout {
struct Slot {
    float left = 0;
    float right = 0;
    bool visible() const { return right > left; }
};

struct Toolbar {
    Slot prev, play, next, close, fullscreen, minimize, pin, playlist, speed, volume, clip, save;
    float infoEnd = 0;
    bool volumeNumber = false;
};

inline Toolbar arrangeToolbar(float width, bool photo, bool siblings,
                              float speedWidth, bool wantVolumeNumber, bool canClip = false, bool editing = false) {
    Toolbar bar;
    float center = width * 0.5f;
    float limit = 10;
    if (!photo) {
        bar.play = {center - 17, center + 17};
        float half = 17;
        if (siblings && width >= 110) {
            bar.prev = {center - 51, center - 19};
            bar.next = {center + 19, center + 51};
            half = 51;
        }
        bar.infoEnd = center - half - 6;
        limit = center + half + 6;
    }

    // Reserve buttons in priority order, then place them in the usual visual order.
    float right = width - 10;
    float available = right - limit;
    auto reserve = [&](float size) {
        if (available < size + 2) return false;
        available -= size + 2;
        return true;
    };
    bool close = reserve(36);
    bool clip = !photo && canClip && reserve(32);
    bool save = editing && reserve(64);
    bool list = reserve(32);
    bool speed = reserve(speedWidth);
    bool volume = !photo && reserve(32);
    bool fullscreen = reserve(31);
    bool minimize = reserve(31);
    bool pin = reserve(31);
    bar.volumeNumber = volume && wantVolumeNumber && available >= 26;
    auto place = [&](Slot& slot, bool show, float size) {
        if (!show) return;
        slot = {right - size, right};
        right -= size + 2;
    };
    place(bar.close, close, 36);
    place(bar.fullscreen, fullscreen, 31);
    place(bar.minimize, minimize, 31);
    place(bar.pin, pin, 31);
    place(bar.save, save, 64);
    place(bar.clip, clip, 32);
    place(bar.playlist, list, 32);
    place(bar.speed, speed, speedWidth);
    place(bar.volume, volume, bar.volumeNumber ? 58 : 32);
    if (photo) bar.infoEnd = right - 4;
    return bar;
}

struct Size { int w, h; };

inline Size fitMedia(int w, int h, int workW, int workH, float dpiScale) {
    double upper = (std::min)(0.84 * workW / w, 0.84 * workH / h);
    double lower = 260.0 * dpiScale / (std::max)(w, h);
    double scale = (std::min)(upper, (std::max)(1.0, lower));
    return {(std::max)(1, static_cast<int>(std::round(w * scale))),
            (std::max)(1, static_cast<int>(std::round(h * scale)))};
}

// Both axes may have rounded to the nearest pixel on the previous fit.
inline bool matchesAspect(int windowW, int windowH, int mediaW, int mediaH) {
    return windowW > 0 && windowH > 0 &&
        std::abs(static_cast<double>(windowW) * mediaH -
                 static_cast<double>(windowH) * mediaW) <= (static_cast<double>(mediaW) + mediaH) * 0.5;
}
}
