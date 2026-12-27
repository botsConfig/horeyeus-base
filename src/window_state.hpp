#pragma once
// Remembers where the browser window was (size, position, maximized) so it reopens the same way.
// Pure logic and one small file, `window-state.ini` in the data root; no GTK in here. The native side
// (browser_ui.cpp) reads the window geometry, calls save() after a quiet moment, and calls load() +
// clamp_to_monitor() at start-up.

#include "platform.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

namespace horeyeus::window_state {

constexpr int kMinWidth = 400;
constexpr int kMinHeight = 300;
constexpr int kMaxExtent = 32000;  // sanity limit for any size or coordinate in the file

struct WindowState {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool maximized = false;
    bool operator==(const WindowState& o) const {
        return x == o.x && y == o.y && w == o.w && h == o.h && maximized == o.maximized;
    }
};

// A monitor's work area in the same coordinate space as WindowState::x / y.
struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

inline bool valid_size(int w, int h) { return w >= kMinWidth && h >= kMinHeight && w <= kMaxExtent && h <= kMaxExtent; }

inline std::string serialize(const WindowState& s) {
    return "x=" + std::to_string(s.x) + "\ny=" + std::to_string(s.y) + "\nw=" + std::to_string(s.w) + "\nh=" +
           std::to_string(s.h) + "\nmaximized=" + (s.maximized ? "1" : "0") + "\n";
}

namespace detail {
inline bool parse_int(const std::string& v, int& out) {
    if (v.empty() || v.size() > 7) return false;
    size_t i = (v[0] == '-') ? 1 : 0;
    if (i == v.size()) return false;
    long n = 0;
    for (; i < v.size(); ++i) {
        if (v[i] < '0' || v[i] > '9') return false;
        n = n * 10 + (v[i] - '0');
    }
    if (v[0] == '-') n = -n;
    if (n < -kMaxExtent || n > kMaxExtent) return false;
    out = static_cast<int>(n);
    return true;
}
}  // namespace detail

// Reads the file text. nullopt when w or h is missing, not a number, or below 400x300 (or absurdly large).
// x and y default to 0 when absent; unknown keys and blank lines are ignored.
inline std::optional<WindowState> parse(const std::string& text) {
    if (text.size() > 4096) return std::nullopt;
    WindowState s;
    bool have_w = false, have_h = false;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        if (key == "x") { if (!detail::parse_int(val, s.x)) return std::nullopt; }
        else if (key == "y") { if (!detail::parse_int(val, s.y)) return std::nullopt; }
        else if (key == "w") { if (!detail::parse_int(val, s.w)) return std::nullopt; have_w = true; }
        else if (key == "h") { if (!detail::parse_int(val, s.h)) return std::nullopt; have_h = true; }
        else if (key == "maximized") s.maximized = val == "1";
    }
    if (!have_w || !have_h || !valid_size(s.w, s.h)) return std::nullopt;
    return s;
}

// Fits the saved window into the monitor so it can never reopen off-screen: the size is cut down to the monitor
// (but never below the 400x300 minimum) and the position is moved to keep the whole window inside.
inline WindowState clamp_to_monitor(WindowState s, const Rect& mon) {
    if (mon.w <= 0 || mon.h <= 0) return s;  // unknown monitor: leave it alone
    if (s.w > mon.w) s.w = mon.w;
    if (s.h > mon.h) s.h = mon.h;
    if (s.w < kMinWidth) s.w = kMinWidth;
    if (s.h < kMinHeight) s.h = kMinHeight;
    int max_x = mon.x + mon.w - s.w;
    int max_y = mon.y + mon.h - s.h;
    if (max_x < mon.x) max_x = mon.x;  // monitor smaller than the minimum: top-left corner wins
    if (max_y < mon.y) max_y = mon.y;
    if (s.x < mon.x) s.x = mon.x;
    if (s.x > max_x) s.x = max_x;
    if (s.y < mon.y) s.y = mon.y;
    if (s.y > max_y) s.y = max_y;
    return s;
}

inline std::filesystem::path state_file(const std::string& data_root) {
    return std::filesystem::path(data_root) / "window-state.ini";
}

inline std::optional<WindowState> load(const std::string& data_root) {
    std::ifstream in(state_file(data_root), std::ios::binary);
    if (!in) return std::nullopt;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return parse(text);
}

// 0600 through a temp file and a rename, like the other saved files. Sizes below the minimum are not written.
inline bool save(const std::string& data_root, const WindowState& s) {
    if (!valid_size(s.w, s.h)) return false;
    std::error_code ec;
    std::filesystem::create_directories(data_root, ec);
    return platform::write_private_file(state_file(data_root), serialize(s));
}

}  // namespace horeyeus::window_state
