// [fix] Pure decisions for the Linux UI fixes: host-side mouse gestures, the cookie keep list at exit, the minimum font size.
// No GTK or WebKit calls here, so everything is unit-tested (tests/test_notes.inc).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

namespace horeyeus::ui_fix {

// ==================== MOUSE GESTURES (right button drag) ====================
// WebKitGTK fires the page's contextmenu event on right-button PRESS and the GTK menu then grabs the pointer, so a page
// script never sees the drag. The host follows the drag instead. The rules are those of the old page script
// (content_scripts.hpp gestures_js, classify): a pointer that gets 30 px or more away from the press marks a gesture;
// every move of 16 px or more along the dominant axis (measured from the last anchor) adds a direction L/R/U/D, a
// direction equal to the last one is not added again; the path must be exactly "L" (back), "R" (forward), "UD" (reload) or
// "DR" (close the tab). Anything else, and any drag under 30 px, is no gesture.
class GestureTracker {
public:
    static constexpr double kMinDrag = 30.0;
    static constexpr double kStep = 16.0;
    static constexpr int kMaxMoves = 4096;  // motion events looked at per press; later ones are ignored

    void begin(double x, double y) {
        active_ = true;
        sx_ = ax_ = x;
        sy_ = ay_ = y;
        max_drag_ = 0.0;
        moves_ = 0;
        path_.clear();
    }
    bool active() const { return active_; }
    void reset() { active_ = false; path_.clear(); max_drag_ = 0.0; moves_ = 0; }
    // The pointer moved to (x, y) with the button still held.
    void move(double x, double y) {
        if (!active_ || moves_ >= kMaxMoves) return;
        ++moves_;
        const double d = std::sqrt((x - sx_) * (x - sx_) + (y - sy_) * (y - sy_));
        if (d > max_drag_) max_drag_ = d;
        const double dx = x - ax_, dy = y - ay_;
        char dir = 0;
        if (std::fabs(dx) >= std::fabs(dy) && std::fabs(dx) >= kStep) dir = dx < 0 ? 'L' : 'R';
        else if (std::fabs(dy) > std::fabs(dx) && std::fabs(dy) >= kStep) dir = dy < 0 ? 'U' : 'D';
        if (dir) {
            if (path_.empty() || path_.back() != dir) {
                if (path_.size() < 4) path_.push_back(dir);  // more than two never match: no need to keep them all
            }
            ax_ = x;
            ay_ = y;
        }
    }
    const std::string& path() const { return path_; }
    // "back", "forward", "reload", "close" or "" (no gesture).
    std::string result() const {
        if (!active_ || max_drag_ < kMinDrag) return std::string();
        return classify(path_);
    }
    static std::string classify(const std::string& p) {
        if (p == "L") return "back";
        if (p == "R") return "forward";
        if (p == "UD") return "reload";
        if (p == "DR") return "close";
        return std::string();
    }

private:
    bool active_ = false;
    double sx_ = 0, sy_ = 0, ax_ = 0, ay_ = 0, max_drag_ = 0;
    int moves_ = 0;
    std::string path_;
};

// Whether a right-button press on this view is held back for gesture recognition at all.
inline bool gesture_press_wanted(bool setting_on, bool is_web_page, bool is_goudp_tab) {
    return setting_on && is_web_page && !is_goudp_tab;
}
// Whether a recognised gesture may run: not inside the 300 ms rate limit of the previous one.
inline bool gesture_rate_ok(long long now_ms, long long last_ms) { return last_ms == 0 || now_ms - last_ms >= 300; }

// ==================== CLEAR COOKIES ON EXIT WITH A KEEP LIST ====================
// The browser keeps its WebKit data in a per-run folder that is deleted on exit; only data the user saved
// (saved_data/webkit_data) comes back at the next start. A site on the keep list is the user's explicit choice to keep
// that site's cookies, so at exit the cookie file left after the deletion (it holds only kept cookies) is stored in
// saved_data/webkit_data, created when it does not exist yet.
struct CookieExitPlan {
    bool remove_saved = false;  // delete the stored cookie files first (they may hold cookies of sites no longer kept)
    bool create_dir = false;    // saved_data/webkit_data must be created (private mode) before the copy
    bool copy = false;          // copy the live cookie files (private file mode)
};
inline CookieExitPlan cookie_exit_plan(bool deletion_complete, bool keep_list_set, std::size_t kept_cookies, bool saved_dir_exists,
                                       bool live_cookie_file_exists) {
    CookieExitPlan p;
    p.remove_saved = saved_dir_exists;
    // Only after every other cookie is confirmed gone, only when something is kept, only when there is a file.
    p.copy = deletion_complete && keep_list_set && kept_cookies > 0 && live_cookie_file_exists;
    p.create_dir = p.copy && !saved_dir_exists;
    return p;
}

// ==================== MINIMUM FONT SIZE ====================
// Settings -> smallest text size applies to web pages only; the browser's own horeyeus:// pages and goudp:// apps keep
// WebKit's default (0).
inline unsigned min_font_for_page(bool is_web_page, int configured) {
    if (!is_web_page) return 0;
    return static_cast<unsigned>(std::clamp(configured, 0, 24));
}

}  // namespace horeyeus::ui_fix
