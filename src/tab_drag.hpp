#pragma once
// Pure helpers for dragging a tab in the tab strip (reorder / pull out into a new window).
// No GUI types, so the maths is unit-tested without a display. Positions are measured along the strip's
// own axis (x for a horizontal strip, y for a vertical one), in strip coordinates.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace horeyeus::tabdrag {

constexpr double kStartThresholdPx = 8.0;  // pointer travel with the button held before a press becomes a drag
constexpr int kPullOutMarginPx = 40;       // distance off the strip (across its axis) that means "open in a new window"
constexpr int kSlideMs = 140;              // ease-out slide of a tab into its new slot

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

// ---- Live preview: the dragged tab follows the pointer, neighbours slide into their new slots -------------
// A tab's visual position is its layout slot plus an offset along the strip axis (applied as a CSS margin pair
// that leaves the strip's total size unchanged). Slots change instantly on a reorder; offsets ease back to 0.

// Ease-out cubic: fast start, gentle stop. `t` is clamped to [0, 1].
inline double ease_out(double t) {
    if (!(t > 0.0)) return 0.0;
    if (t >= 1.0) return 1.0;
    const double u = 1.0 - t;
    return 1.0 - u * u * u;
}

// Offset of a slide that started at `from` px and eases to 0 over `duration_ms`.
inline double slide_offset(double from, double elapsed_ms, int duration_ms = kSlideMs) {
    if (duration_ms <= 0 || elapsed_ms >= duration_ms) return 0.0;
    return from * (1.0 - ease_out(elapsed_ms / duration_ms));
}

// Where a dragged tab of `size` px is drawn when the pointer wants it at `desired` (strip coordinates): kept inside
// the strip, i.e. between the first slot start `lo` and the last slot end `hi`.
inline double clamp_start(double desired, double lo, double hi, double size) {
    const double max_start = hi - size;
    if (max_start < lo) return lo;
    return std::min(std::max(desired, lo), max_start);
}

// Slot the dragged tab belongs in when it is drawn at [visual_start, visual_start + size). It passes a right
// neighbour once its far edge crosses that neighbour's midpoint, and a left neighbour once its near edge crosses
// the neighbour's midpoint - so the tabs swap after about half a tab of overlap and never flicker back.
inline std::size_t target_index_visual(const std::vector<int>& starts, const std::vector<int>& sizes,
                                       std::size_t dragged, double visual_start) {
    if (starts.size() != sizes.size() || dragged >= starts.size()) return dragged;
    const double visual_end = visual_start + sizes[dragged];
    std::size_t target = dragged;
    for (std::size_t i = dragged + 1; i < starts.size(); ++i) {
        if (starts[i] + sizes[i] / 2.0 < visual_end) target = i; else break;
    }
    if (target != dragged) return target;
    for (std::size_t i = dragged; i-- > 0;) {
        if (starts[i] + sizes[i] / 2.0 > visual_start) target = i; else break;
    }
    return target;
}

// Result of moving the tab at index `cur` to index `target`: slot geometry in the new order, and for every
// tab (indexed by its OLD position) how far its slot start moved.
struct Reordered {
    std::vector<int> starts, sizes;  // new order
    std::vector<int> deltas;         // by old index: new slot start - old slot start
};

// Spacing between slots is taken from the existing layout (each tab keeps the gap that follows it).
inline Reordered reorder_layout(const std::vector<int>& starts, const std::vector<int>& sizes,
                                std::size_t cur, std::size_t target) {
    Reordered r;
    const std::size_t n = starts.size();
    r.starts = starts;
    r.sizes = sizes;
    r.deltas.assign(n, 0);
    if (sizes.size() != n || cur >= n || target >= n || cur == target) return r;
    std::vector<int> gap(n, 0);
    for (std::size_t i = 0; i + 1 < n; ++i) gap[i] = std::max(0, starts[i + 1] - starts[i] - sizes[i]);
    if (n > 1) gap[n - 1] = gap[n - 2];
    std::vector<std::size_t> order(n);  // order[new index] = old index
    for (std::size_t i = 0; i < n; ++i) order[i] = i;
    order.erase(order.begin() + static_cast<std::ptrdiff_t>(cur));
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(target), cur);
    const std::size_t lo = std::min(cur, target), hi = std::max(cur, target);
    int pos = starts[lo];
    for (std::size_t k = lo; k <= hi; ++k) {
        const std::size_t old = order[k];
        r.starts[k] = pos;
        r.sizes[k] = sizes[old];
        r.deltas[old] = pos - starts[old];
        pos += sizes[old] + gap[old];
    }
    return r;
}

// CSS margin pair (start side, end side) that shifts a tab by `offset` px along the axis without changing its
// total footprint. `base_*` are the tab's normal margins on those sides.
inline std::pair<int, int> offset_margins(int base_start, int base_end, double offset) {
    const int off = static_cast<int>(std::lround(offset));
    return {base_start + off, base_end - off};
}

}  // namespace horeyeus::tabdrag
