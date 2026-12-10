#pragma once
#include <algorithm>
#include <cmath>

namespace playback {
enum class Resume { skip, save, erase };
inline Resume resumeAction(bool video, double duration, double position, bool ended) {
    if (!video || !std::isfinite(duration) || duration <= 60) return Resume::skip;
    if (ended) return Resume::erase;
    if (!std::isfinite(position) || position < 0) return Resume::skip;
    return duration - position <= 15 ? Resume::erase : Resume::save;
}

// offset is in client pixels from the viewport center. mpv pan is measured
// in scaled image widths/heights, including parts outside the viewport.
inline double anchoredPan(double pan, double offset, double baseSize, double oldZoom, double newZoom) {
    if (baseSize <= 0) return pan;
    return pan + offset / baseSize * (std::exp2(-newZoom) - std::exp2(-oldZoom));
}
}
