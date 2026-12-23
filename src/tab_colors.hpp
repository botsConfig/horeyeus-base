#pragma once
// Tab colours for the Linux tab strip, derived from the active palette so that inactive tabs stand out
// from the strip in every theme, imported ones included.

#include "config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace horeyeus::tabcolors {

// ==================== CONTRAST HELPERS ====================
// WCAG contrast ratio of two #RRGGBB colours (1 to 21).
inline double contrast_ratio(const std::string& a, const std::string& b) {
    const double la = hex_rel_luminance(a) + 0.05, lb = hex_rel_luminance(b) + 0.05;
    return std::max(la, lb) / std::min(la, lb);
}

// Mix of two #RRGGBB colours: t = 0 gives from, t = 1 gives to.
inline std::string mix_hex(const std::string& from, const std::string& to, double t) {
    if (from.size() != 7 || to.size() != 7) return from;
    auto part = [t, &from, &to](size_t i) {
        const long a = std::strtol(from.substr(i, 2).c_str(), nullptr, 16);
        const long b = std::strtol(to.substr(i, 2).c_str(), nullptr, 16);
        return static_cast<unsigned>(std::clamp(std::lround(a + (b - a) * t), 0L, 255L));
    };
    char out[8];
    std::snprintf(out, sizeof out, "#%02X%02X%02X", part(1) & 0xFFu, part(3) & 0xFFu, part(5) & 0xFFu);
    return out;
}

// Moves `from` toward `toward` only as far as needed to reach `ratio` against `against`. When `toward` cannot
// reach it (odd imported palettes), moves toward near-black or white instead.
inline std::string step_to_contrast(const std::string& from, const std::string& toward, const std::string& against, double ratio) {
    const std::string fallback = best_text_on(against);
    for (const std::string& target : {toward, fallback}) {
        for (int i = 0; i <= 100; ++i) {
            const std::string c = mix_hex(from, target, i / 100.0);
            if (contrast_ratio(c, against) >= ratio) return c;
        }
    }
    return fallback;
}

// ==================== TAB COLOURS ====================
struct TabColors {
    std::string fill;         // inactive tab
    std::string hover;        // hovered inactive tab
    std::string active;       // active tab
    std::string line;         // inactive tab border
    std::string text;         // inactive title and close icon
    std::string accent_text;  // accent-coloured title on the active tab
    std::string dot_iso;      // status dots, at least 3:1 on the active fill
    std::string dot_tor;
    std::string dot_split;
};

// strip: the colour actually behind the tabs (bar, or panel for the left placement).
inline TabColors tab_colors(const ThemePalette& pal, const std::string& strip) {
    TabColors t;
    t.fill = step_to_contrast(strip, pal.fg, strip, 1.2);
    t.hover = step_to_contrast(strip, pal.fg, strip, 1.35);
    t.active = step_to_contrast(strip, pal.accent, strip, 1.5);
    t.line = step_to_contrast(strip, pal.fg, strip, 3.0);
    t.text = step_to_contrast(pal.muted, pal.fg, t.fill, 4.5);
    t.accent_text = step_to_contrast(pal.accent, pal.fg, t.active, 4.5);
    t.dot_iso = step_to_contrast(pal.info, pal.fg, t.active, 3.0);
    t.dot_tor = step_to_contrast(pal.tor, pal.fg, t.active, 3.0);
    t.dot_split = step_to_contrast(pal.ok, pal.fg, t.active, 3.0);
    return t;
}

}  // namespace horeyeus::tabcolors
