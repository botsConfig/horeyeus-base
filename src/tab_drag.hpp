#pragma once
// Pure helpers for dragging a tab in the tab strip (reorder / pull out into a new window).
// No GUI types, so the maths is unit-tested without a display. Positions are measured along the strip's
// own axis (x for a horizontal strip, y for a vertical one), in strip coordinates.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus::tabdrag {

constexpr double kStartThresholdPx = 8.0;  // pointer travel with the button held before a press becomes a drag
constexpr int kPullOutMarginPx = 40;       // distance off the strip (across its axis) that means "open in a new window"
constexpr int kSideOutMarginPx = 96;       // distance past the window's end along the strip that still rearranges tabs
constexpr int kScrollEdgePx = 32;          // zone at each end of a scrolled strip where a drag scrolls it
constexpr double kScrollMaxPxPerMs = 0.9;  // scroll speed at the very edge and beyond
constexpr int kSlideMs = 140;              // ease-out slide of a tab into its new slot

// ==================== DRAG GESTURE MATHS ====================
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

// True when a drag left the window (window coordinates along / across the strip's axis). Along the axis the pointer may
// overshoot by `side_margin`, so a quick sideways drag to the first or last slot does not end the rearranging.
inline bool left_window(double along, double across, int len_along, int len_across, int side_margin = kSideOutMarginPx) {
    return across < 0 || across >= len_across || along < -static_cast<double>(side_margin) ||
           along > static_cast<double>(len_along) + side_margin;
}

// Speed (px per ms, negative = towards the start) at which a scrolled strip of visible length `len` moves while a tab
// is held at `pos` (measured from the visible start): 0 in the middle, rising towards the ends.
inline double edge_scroll_speed(double pos, int len) {
    if (len <= 0) return 0.0;
    const double edge = std::min(static_cast<double>(kScrollEdgePx), len / 4.0);
    if (pos < edge) return -kScrollMaxPxPerMs * std::min(1.0, (edge - pos) / edge);
    if (pos > len - edge) return kScrollMaxPxPerMs * std::min(1.0, (pos - (len - edge)) / edge);
    return 0.0;
}

// ==================== LIVE PREVIEW ====================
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

// ==================== HAND-OVER BETWEEN WINDOWS ====================
// A tab dragged out of the strip travels as a tiny payload "url\ntitle" of MIME type kTabMime. It carries nothing
// but the page address and a label: no cookies, no session, no bridge token. The receiving window opens it as a
// new tab under its own privacy mode. Everything arriving from another process is untrusted, so decode validates.

inline constexpr const char* kTabMime = "application/x-horeyeus-tab";
constexpr std::size_t kMaxPayloadBytes = 16 * 1024;  // whole payload
constexpr std::size_t kMaxUrlBytes = 8 * 1024;
constexpr std::size_t kMaxTitleBytes = 256;

struct TabPayload {
    std::string url, title;
};

// True for an address another window may open: http://, https:// or the browser's own horeyeus:// pages, with
// something after the scheme, within kMaxUrlBytes, and without whitespace or control characters.
inline bool transferable_url(const std::string& url) {
    if (url.empty() || url.size() > kMaxUrlBytes) return false;
    for (unsigned char c : url) if (c <= 0x20 || c == 0x7f) return false;
    auto starts = [&](const char* scheme) {
        const std::size_t n = std::char_traits<char>::length(scheme);
        if (url.size() <= n) return false;  // nothing after the scheme
        for (std::size_t i = 0; i < n; ++i) {
            char c = url[i];
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (c != scheme[i]) return false;
        }
        return true;
    };
    return starts("http://") || starts("https://") || starts("horeyeus://");
}

// Label text safe to carry: control characters (newlines included) become spaces, runs of spaces collapse, the
// result is trimmed and cut to kMaxTitleBytes without splitting a UTF-8 sequence.
inline std::string clean_title(const std::string& raw) {
    std::string out;
    bool space = true;  // leading spaces are dropped
    for (unsigned char c : raw) {
        const bool ws = c < 0x20 || c == 0x7f || c == ' ';
        if (ws) {
            if (!space) out.push_back(' ');
            space = true;
        } else {
            out.push_back(static_cast<char>(c));
            space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > kMaxTitleBytes) {
        std::size_t cut = kMaxTitleBytes;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;  // do not end inside a sequence
        out.resize(cut);
        while (!out.empty() && out.back() == ' ') out.pop_back();
    }
    return out;
}

// "url\ntitle", or an empty string when the address may not leave the window.
inline std::string encode_payload(const std::string& url, const std::string& title) {
    if (!transferable_url(url)) return std::string();
    return url + "\n" + clean_title(title);
}

// Parses and validates a payload. nullopt for anything oversized, containing NUL, not "url[\ntitle]", or whose
// address is not transferable.
inline std::optional<TabPayload> decode_payload(const char* data, std::size_t len) {
    if (!data || len == 0 || len > kMaxPayloadBytes) return std::nullopt;
    const std::string raw(data, len);
    if (raw.find('\0') != std::string::npos) return std::nullopt;
    const std::size_t nl = raw.find('\n');
    TabPayload p;
    p.url = raw.substr(0, nl);
    if (!transferable_url(p.url)) return std::nullopt;
    if (nl != std::string::npos) p.title = clean_title(raw.substr(nl + 1));
    return p;
}

}  // namespace horeyeus::tabdrag
