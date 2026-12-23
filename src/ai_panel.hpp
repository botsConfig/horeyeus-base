#pragma once
// The AI as a drop-down panel under the toolbar's AI button (Linux). Pure rules only, so they are tested without GTK:
// the panel size, which addresses the panel page belongs to, and where its links may go.
#include <algorithm>
#include <cmath>
#include <string>

namespace horeyeus::ai_panel {

// The page the panel shows: the normal AI page with a query flag that asks for the compact layout.
inline constexpr const char* kPanelUrl = "horeyeus://ai/?panel=1";

struct Size { int w = 0; int h = 0; };

// About 420 x 600 px times the UI scale, kept inside the window: 24 px of room on the sides and below, and the toolbar
// above (toolbar_bottom = y of the lower edge of the AI button in window coordinates). Never smaller than a usable box.
inline Size clamp_size(double ui_scale, int window_w, int window_h, int toolbar_bottom) {
    const double sc = std::isfinite(ui_scale) ? std::clamp(ui_scale, 0.75, 2.0) : 1.0;
    constexpr int kMin = 220;
    Size s;
    s.w = static_cast<int>(std::lround(420 * sc));
    s.h = static_cast<int>(std::lround(600 * sc));
    s.w = std::max(kMin, std::min(s.w, window_w - 24));
    s.h = std::max(kMin, std::min(s.h, window_h - std::max(0, toolbar_bottom) - 24));
    return s;
}

// True when the address asks for the compact layout (?panel=1, in the query only).
inline bool wants_panel_layout(const std::string& uri) {
    const size_t q = uri.find('?');
    if (q == std::string::npos) return false;
    const size_t hash = uri.find('#', q);
    const size_t end = hash == std::string::npos ? uri.size() : hash;
    const std::string query = uri.substr(q + 1, end - q - 1);
    size_t pos = 0;
    while (pos <= query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos) amp = query.size();
        if (query.compare(pos, amp - pos, "panel=1") == 0) return true;
        pos = amp + 1;
    }
    return false;
}

// The panel view may only ever show the AI page. Anything else it is asked to open (a link in an answer, the
// Ollama link, a pop-up) goes to a real browser tab instead.
inline bool stays_in_panel(const std::string& uri) {
    if (uri == "about:blank") return true;
    const std::string base = "horeyeus://ai";
    if (uri.rfind(base, 0) != 0) return false;
    if (uri.size() == base.size()) return true;
    const char c = uri[base.size()];
    return c == '/' || c == '?' || c == '#';
}

} // namespace horeyeus::ai_panel
