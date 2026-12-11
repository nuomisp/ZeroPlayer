#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

struct ClipSelection {
    double start, end;
    std::optional<double> marker;
    bool markedPair = false;

    void setEdge(bool left, double t) {
        if (left) start = std::min(t, end);
        else end = std::max(t, start);
        marker.reset();
    }

    void mark(double t) {
        if (markedPair) {
            setEdge(std::abs(t - start) <= std::abs(t - end), t);
        } else if (marker) {
            start = std::min(*marker, t);
            end = std::max(*marker, t);
            marker.reset();
            markedPair = true;
        } else {
            marker = t;
        }
    }
};
