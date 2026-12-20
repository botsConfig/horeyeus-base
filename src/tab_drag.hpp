#pragma once
// Pure helpers for dragging a tab in the tab strip (reorder / pull out into a new window).
// No GUI types, so the maths is unit-tested without a display. Positions are measured along the strip's
// own axis (x for a horizontal strip, y for a vertical one), in strip coordinates.

#include <cmath>
#include <cstddef>
#include <vector>

namespace horeyeus::tabdrag {

constexpr double kStartThresholdPx = 8.0;  // pointer travel with the button held before a press becomes a drag
constexpr int kPullOutMarginPx = 40;       // distance off the strip (across its axis) that means "open in a new window"
constexpr int kSnapFadeMs = 120;           // fade of a tab that snapped into a new slot

// True once the pointer moved far enough from where it was pressed to count as a drag.
inline bool exceeds_threshold(double dx, double dy, double threshold = kStartThresholdPx) {
    return std::hypot(dx, dy) > threshold;
}

// Slot (index among all tabs) the dragged tab belongs in for the pointer position `pointer`.
// `starts[i]` / `sizes[i]` describe tab i in its current slot. The dragged tab moves past a neighbour once the
// pointer crosses that neighbour's midpoint, so the result is the number of other tabs whose midpoint is left
// of the pointer. Returns `dragged` unchanged for bad input.
inline std::size_t target_index(const std::vector<int>& starts, const std::vector<int>& sizes,
                                std::size_t dragged, double pointer) {
    if (starts.size() != sizes.size() || dragged >= starts.size()) return dragged;
    std::size_t before = 0;
    for (std::size_t i = 0; i < starts.size(); ++i) {
        if (i == dragged) continue;
        const double mid = starts[i] + sizes[i] / 2.0;
        if (mid < pointer) ++before;
    }
    return before;
}

// True when the pointer is more than `margin` outside the strip across its axis (above/below a horizontal
// strip, left/right of a vertical one). `cross` is the pointer position across the axis, `extent` the strip's
// size across the axis.
inline bool pulled_out(double cross, int extent, int margin = kPullOutMarginPx) {
    return cross < -static_cast<double>(margin) || cross > static_cast<double>(extent) + margin;
}

// True when a point (window coordinates) lies outside the window's client area.
inline bool outside_window(double x, double y, int width, int height) {
    return x < 0 || y < 0 || x >= width || y >= height;
}

}  // namespace horeyeus::tabdrag
