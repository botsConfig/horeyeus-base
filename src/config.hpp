#pragma once
// Settings model for the browser: UserConfig (config.ini, themes, share codes), account session and legacy data migration.

#include "platform.hpp"
#include "beta_layouts.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace horeyeus {

// ==================== LEGACY COMPATIBILITY (PRE-RENAME) ====================
// Builds released before the 2026-11 rename stored user data under "prowseir-base", used the
// internal "prowseir://" scheme and pointed at the old Worker origin. Carry that state forward.
inline constexpr const char* kDefaultOrigin = "https://horeyeus.com";
inline constexpr const char* kLegacyOrigin = "https://prowseir.prowseir.workers.dev";
inline constexpr const char* kLegacyDataDirName = "prowseir-base";
inline constexpr const char* kLegacyScheme = "prowseir://";

// Linux window buttons (close / minimize / maximize) colours, macOS traffic-light palette.
inline constexpr const char* kTrafficClose = "#FF5F57";
inline constexpr const char* kTrafficMin = "#FEBC2E";
inline constexpr const char* kTrafficZoom = "#28C840";

// Rewrites a saved URL from a legacy build (old origin / old internal scheme) to the current one.
inline std::string migrate_legacy_url(std::string v) {
    const std::string legacy_origin(kLegacyOrigin);
    if (v.rfind(legacy_origin, 0) == 0) {
        const char next = v.size() > legacy_origin.size() ? v[legacy_origin.size()] : '/';
        if (next == '/' || next == '?' || next == '#') v = std::string(kDefaultOrigin) + v.substr(legacy_origin.size());
    }
    const std::string legacy_scheme(kLegacyScheme);
    if (v.size() >= legacy_scheme.size()) {
        std::string head = v.substr(0, legacy_scheme.size());
        std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (head == legacy_scheme) v = "horeyeus://" + v.substr(legacy_scheme.size());
    }
    return v;
}

// ==================== URL ENCODING ====================
inline std::string url_encode(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out += "%20";
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
            out += buf;
        }
    }
    return out;
}

// ==================== THEME PALETTE TYPES ====================
enum class ThemeMode {
    DarkObsidian = 0,      // Balanced high-contrast obsidian (#090B10 + #FFFFFF + #FFD400)
    PureBlack = 1,         // Pure OLED black (#000000 + #FFFFFF + #FFD400)
    HighContrastLight = 2, // Crisp high-contrast daylight (#F8F9FA + #0A0A0A + #B86B00)
    CyberpunkNeon = 3,     // Midnight violet/black (#07040F + #00F0FF + #FF2A85)
    SolarizedDark = 4,     // Deep Solarized teal (#002B36 + #FDF6E3 + #B58900)
    EmeraldMatrix = 5,     // Terminal phosphor green (#040A06 + #D8FFE4 + #00FF66)
    CrimsonHorus = 6,      // Royal Horus crimson & gold (#0D0507 + #FFF5F5 + #FF3355)
    PirateNight = 7,       // Pirate octopus, dark: plum hull, cream text, orange accent, gold trim
    PirateDay = 8,         // Pirate octopus, light: cream sail, plum text, purple accent
    CustomShared = 9       // User-created or community-shared custom theme (PTHEME1 / .ptheme)
};

struct ThemePalette {
    std::string bg;
    std::string bar;
    std::string panel;
    std::string card;
    std::string fg;
    std::string muted;
    std::string border;
    std::string strong;
    std::string accent;
    std::string accent_fg;
    std::string ok;
    std::string info;
    std::string danger;
    bool is_light = false;
    // Optional tokens (2.4+). Empty means "derive": see with_derived_colors().
    std::string tor;       // Tor tab / toggle colour (was hardcoded #A855F7)
    std::string on_ok;     // text on an `ok` background
    std::string on_danger; // text on a `danger` background
};

// Perceived luminance test shared by the palette helpers and UserConfig.
inline bool is_hex_light(const std::string& hex) {
    if (hex.size() != 7 || hex[0] != '#') return false;
    auto d = [](char x) -> int {
        if (x >= '0' && x <= '9') return x - '0';
        if (x >= 'A' && x <= 'F') return x - 'A' + 10;
        if (x >= 'a' && x <= 'f') return x - 'a' + 10;
        return 0;
    };
    auto hv = [&](char a, char b) { return d(a) * 16 + d(b); };
    const int r = hv(hex[1], hex[2]), g = hv(hex[3], hex[4]), b = hv(hex[5], hex[6]);
    return (r * 299 + g * 587 + b * 114) / 1000 >= 150;
}

inline double hex_rel_luminance(const std::string& hex) {
    if (hex.size() != 7 || hex[0] != '#') return 0.0;
    auto d = [](char x) -> int { if (x >= '0' && x <= '9') return x - '0'; if (x >= 'A' && x <= 'F') return x - 'A' + 10; if (x >= 'a' && x <= 'f') return x - 'a' + 10; return 0; };
    auto ch = [&](size_t i) { const double v = (d(hex[i]) * 16 + d(hex[i + 1])) / 255.0; return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * ch(1) + 0.7152 * ch(3) + 0.0722 * ch(5);
}
// Text colour with the higher WCAG contrast on bg: near-black #0E0E14 or white.
inline std::string best_text_on(const std::string& bg) {
    const double l = hex_rel_luminance(bg);
    return (l + 0.05) / (0.0045 + 0.05) >= 1.05 / (l + 0.05) ? "#0E0E14" : "#FFFFFF";
}

// Fills the optional palette tokens from the required ones so every reskin and every
// imported PTHEME1/.ptheme (old or new) has usable values.
inline ThemePalette with_derived_colors(ThemePalette p) {
    if (p.tor.empty()) p.tor = p.is_light ? "#7C3AED" : "#A855F7";
    if (p.on_ok.empty()) p.on_ok = best_text_on(p.ok);
    if (p.on_danger.empty()) p.on_danger = is_hex_light(p.danger) ? "#0E0E14" : "#FFFFFF";
    return p;
}

// The AI companion and the debug-log setting exist in all three UIs (browser_ui.cpp, browser_ui_macos.mm,
// browser_ui_windows.cpp). A port that lacks them sets this to false to hide the Settings rows and the ai shortcut.
inline constexpr bool kAiCompanionAvailable = true;

// ==================== USER CONFIG ====================
struct UserConfig {
    // Transient per-session capability token (never persisted to config.ini or exposed to external origins)
    std::string bridge_token = new_bridge_token();
    static std::string new_bridge_token() {
        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(32);
        std::random_device rd;
        for (int i = 0; i < 16; ++i) {
            const unsigned v = rd();
            out.push_back(kHex[(v >> 4) & 0xF]);
            out.push_back(kHex[v & 0xF]);
        }
        return out;
    }

    ThemeMode theme = ThemeMode::DarkObsidian;
    bool has_custom_theme = false;
    std::string custom_theme_label = "Custom Shared";
    ThemePalette custom_palette = {"#090B10", "#11141C", "#0D1017", "#131722", "#FFFFFF", "#B6BFCC",
                                   "#353E52", "#FFFFFF", "#FFD400", "#000000", "#00E5A8", "#00D4FF", "#FF4D4D", false};
    std::string search_engine = "ddg"; // ddg | wikipedia | scholar | brave | startpage
    double default_zoom = 1.0;
    bool strict_tracker_block_on_start = false;
    bool allow_popups = true;
    bool vim_mode_enabled = false;
    bool hardware_acceleration = false;
    bool strip_tracking_params = false;
    bool auto_fullscreen_videos = false;
    bool smooth_media_playback = true;
    bool auto_update_enabled = true;
    bool password_manager_enabled = true; // built-in "Password Manager" extension
    bool engagement_badges_enabled = true; // home page streak, rings, badges (local only)
    // AI companion (see ai_core.hpp). Secrets are NOT kept here: they live in ai_secrets.hpp.
    std::string ai_mode = "off";        // off | local | sub | byok
    std::string ai_onboarded_version;   // AI options revision the user last answered (see ai_core.hpp)
    std::string ai_local_model;         // "" = auto (largest tier that fits), else a tier model tag
    int ai_idle_unload_min = 10;        // local model unload after N idle minutes (1..240)
    bool debug_logs_enabled = false;    // opt-in: redacted debug log + upload triggers
    bool suggestion_animation_enabled = true; // suggestion lists fade in (off, or reduced motion: instant)
    bool web_suggestions_enabled = true;  // live suggestions from the search provider while typing (never in Tor mode)
    bool linux_window_buttons = true;      // Linux: macOS-style close/min/max buttons in the thin row above the tabs (on by default; off in Settings)
    bool bookmarks_bar_enabled = false;    // Linux: row of bookmarks under the toolbar (Ctrl+Shift+B, Settings -> Tabs and browsing)
    bool theme_follows_reskin = true;   // false once the user picks colours themselves
    // Start page blocks (Settings -> Appearance -> Start page). Search always stays.
    bool home_show_greeting = true;
    bool home_show_sites = true;
    bool home_show_tools = true;
    bool home_show_driftline = true;
    std::string home_background;        // "" = theme colour, or #RRGGBB (an image is a file, see home_background_path)
    bool home_background_image = false; // use the picture saved with Settings -> Start page
    std::string home_art;  // "" or a scene name (page_art "scene/<name>"), drawn for the current light or dark theme
    // Brand mark on the built-in pages (Settings -> Appearance -> Logo): classic | eye | pirate | pirate_deluxe.
    // Only the mark on those pages follows it; the window icon, tab icons and toolbar stay as they are.
    std::string brand_logo = "classic";
    // Text and motion of the built-in pages
    std::string page_font = "default";  // default | system | serif | mono | rounded
    int page_text_size = 100;           // percent, 80 to 150
    bool page_animations = true;
    // Tabs on Linux and Windows: they shrink with the window
    std::string tab_min_size = "tiny";       // tiny | small | readable: how far tabs shrink before the strip scrolls
    std::string tab_close_button = "hover";  // hover | always | active: which tabs show the close button
    std::string tab_drag_mode = "animated";  // animated | instant | off: dragging a tab along the strip rearranges the tabs
    bool set_tab_drag_mode(const std::string& v) {
        if (v != "animated" && v != "instant" && v != "off") return false;
        tab_drag_mode = v;
        return true;
    }
    bool set_tab_min_size(const std::string& v) {
        if (v != "tiny" && v != "small" && v != "readable") return false;
        tab_min_size = v;
        return true;
    }
    bool set_tab_close_button(const std::string& v) {
        if (v != "hover" && v != "always" && v != "active") return false;
        tab_close_button = v;
        return true;
    }

    // Startup and tabs
    bool restore_tabs = false;          // reopen last session's tabs (never Tor or isolated tabs)
    std::string new_tab_page = "home";  // home | blank | homepage
    std::string custom_search_url;      // https://...%s... used when search_engine is "custom"
    std::string download_dir;           // "" = the system Downloads folder
    std::string corner_style = "round"; // square | round | angle-s | angle-l (Appearance -> Corners)
    std::string ui_language = "en"; // en | fr | de | ru | es | zh (built-in pages only)
    std::string homepage = "horeyeus://home/";
    std::string extensions_store_url = std::string(kDefaultOrigin) + "/extensions";
    std::string forum_url = std::string(kDefaultOrigin) + "/forum";
    std::string update_manifest_url = std::string(kDefaultOrigin) + "/api/releases";

    // Opt-In Privacy Suite (Collapsed into Free Base — ALL OFF / 100% by default, 1-click toggleable)
    double ui_scale = 1.0;
    bool isolate_tabs = false;
    bool tor_whole_browser = false;
    bool js_blocker_enabled = false;
    int tor_socks_port = 9050;

    // Developer beta layouts (HOREYEUS_DEV=1 only; see beta_layouts.hpp)
    beta::Layout beta;

    // ==================== SESSION, PATHS AND SCALE ====================
    void reset_session_privacy_controls() {
        isolate_tabs = false;
        tor_whole_browser = false;
        js_blocker_enabled = false;
        ui_scale = 1.0;
    }

    void set_ui_scale(double s) {
        if (std::isfinite(s)) ui_scale = std::clamp(s, 0.75, 2.0);
    }

    std::string config_path() const {
        return (std::filesystem::path(data_root_dir()) / "config.ini").string();
    }

    std::string extensions_dir() const {
        return (std::filesystem::path(data_root_dir()) / "extensions").string();
    }

    static std::string data_root_dir() {
        return platform::user_data_dir("horeyeus-base");
    }

    // ==================== THEME LIST AND SANITIZERS ====================
    static const std::vector<std::pair<std::string, std::string>>& all_themes() {
        static const std::vector<std::pair<std::string, std::string>> kThemes = {
            {"obsidian", "Playful Violet"},
            {"oled", "Velvet Night"},
            {"light", "Lavender Day"},
            {"cyberpunk", "Sunset Pop"},
            {"solarized", "Ocean Drift"},
            {"emerald", "Mint Meadow"},
            {"crimson", "Berry Glow"},
            {"pirate", "Pirate Night"},
            {"pirate-day", "Pirate Day"}
        };
        return kThemes;
    }

    static std::string sanitize_hex_color(const std::string& raw, const std::string& fallback) {
        std::string s;
        for (unsigned char c : raw) {
            if (!std::isspace(c)) s.push_back(static_cast<char>(c));
        }
        if (!s.empty() && s.front() == '#') s.erase(s.begin());
        if (s.size() == 3) {
            std::string exp;
            for (char c : s) { exp.push_back(c); exp.push_back(c); }
            s = exp;
        }
        if (s.size() != 6) return fallback;
        std::string out = "#";
        for (unsigned char c : s) {
            if (!std::isxdigit(c)) return fallback;
            out.push_back(static_cast<char>(std::toupper(c)));
        }
        return out;
    }

    static bool is_hex_light(const std::string& hex) { return horeyeus::is_hex_light(hex); }

    static std::string sanitize_theme_label(const std::string& raw) {
        std::string out;
        for (unsigned char c : raw) {
            if (std::isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '.') {
                if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
                out.push_back(static_cast<char>(c));
            }
            if (out.size() >= 36) break;
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        return out.empty() ? "Custom Shared" : out;
    }

    static std::string url_decode_simple(const std::string& raw) {
        std::string out;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '%' && i + 2 < raw.size() &&
                std::isxdigit(static_cast<unsigned char>(raw[i + 1])) &&
                std::isxdigit(static_cast<unsigned char>(raw[i + 2]))) {
                unsigned int v = 0;
                std::istringstream hs(raw.substr(i + 1, 2));
                hs >> std::hex >> v;
                out.push_back(static_cast<char>(v));
                i += 2;
            } else if (raw[i] == '+') {
                out.push_back(' ');
            } else {
                out.push_back(raw[i]);
            }
        }
        return out;
    }

    // ==================== THEME SELECTION ====================
    std::string theme_name() const {
        switch (theme) {
            case ThemeMode::DarkObsidian: return "obsidian";
            case ThemeMode::PureBlack: return "oled";
            case ThemeMode::HighContrastLight: return "light";
            case ThemeMode::CyberpunkNeon: return "cyberpunk";
            case ThemeMode::SolarizedDark: return "solarized";
            case ThemeMode::EmeraldMatrix: return "emerald";
            case ThemeMode::CrimsonHorus: return "crimson";
            case ThemeMode::PirateNight: return "pirate";
            case ThemeMode::PirateDay: return "pirate-day";
            case ThemeMode::CustomShared: return has_custom_theme ? "custom" : "obsidian";
        }
        return "obsidian";
    }

    std::string theme_display_label() const {
        if (theme == ThemeMode::CustomShared && has_custom_theme) return custom_theme_label;
        const std::string cur = theme_name();
        for (const auto& [k, lbl] : all_themes()) {
            if (k == cur) return lbl;
        }
        return "Obsidian";
    }

    void set_theme_by_name(const std::string& n) {
        if (n.rfind("PTHEME1:", 0) == 0) {
            import_shared_theme(n, true);
            return;
        }
        if (n == "custom" && has_custom_theme) theme = ThemeMode::CustomShared;
        else if (n == "oled" || n == "black") theme = ThemeMode::PureBlack;
        else if (n == "light" || n == "daylight") theme = ThemeMode::HighContrastLight;
        else if (n == "cyberpunk" || n == "neon") theme = ThemeMode::CyberpunkNeon;
        else if (n == "solarized" || n == "teal") theme = ThemeMode::SolarizedDark;
        else if (n == "emerald" || n == "matrix" || n == "green") theme = ThemeMode::EmeraldMatrix;
        else if (n == "crimson" || n == "horus" || n == "red") theme = ThemeMode::CrimsonHorus;
        else if (n == "pirate" || n == "pirate-night") theme = ThemeMode::PirateNight;
        else if (n == "pirate-day") theme = ThemeMode::PirateDay;
        else theme = ThemeMode::DarkObsidian;
    }

    void cycle_theme() {
        int count = has_custom_theme ? 10 : 9;
        int next = (static_cast<int>(theme) + 1) % count;
        theme = static_cast<ThemeMode>(next);
    }

    ThemePalette palette() const { return with_derived_colors(palette_preset()); }

    ThemePalette palette_preset() const {
        switch (theme) {
            case ThemeMode::CustomShared:
                if (has_custom_theme) return custom_palette;
                [[fallthrough]];
            case ThemeMode::PureBlack:
                if (theme == ThemeMode::PureBlack)
                    return {"#08040F", "#130B22", "#1B1030", "#160D28", "#FFFFFF", "#CBBBE0",
                            "#3C2859", "#A77EE0", "#FFF066", "#160D2B", "#52F7C4", "#C084FC", "#FF6685", false};
                [[fallthrough]];
            case ThemeMode::HighContrastLight:
                if (theme == ThemeMode::HighContrastLight)
                    return {"#F7F7FA", "#FFFFFF", "#FFFFFF", "#F0F0F5", "#16161C", "#5E5E6E",
                            "#E2E2EA", "#0E0E14", "#5B5BF0", "#FFFFFF", "#1E9E5A", "#2E7FD9", "#D93A3A", true};
                [[fallthrough]];
            case ThemeMode::CyberpunkNeon:
                if (theme == ThemeMode::CyberpunkNeon)
                    return {"#221036", "#33184F", "#3F1E61", "#381B57", "#FFF6FB", "#E6C5DE",
                            "#6E3B8F", "#FF85B3", "#FFB84D", "#261038", "#6CF0C8", "#FF85B3", "#FF5E84", false};
                [[fallthrough]];
            case ThemeMode::SolarizedDark:
                if (theme == ThemeMode::SolarizedDark)
                    return {"#0F1C2E", "#162942", "#1D3454", "#182E4A", "#F5F9FF", "#B8CAE0",
                            "#31517A", "#7EE8FA", "#7EE8FA", "#0B1929", "#5EF2C2", "#93C5FD", "#FF758F", false};
                [[fallthrough]];
            case ThemeMode::EmeraldMatrix:
                if (theme == ThemeMode::EmeraldMatrix)
                    return {"#0E1F1C", "#152E29", "#1C3B35", "#17332D", "#F4FFFB", "#B7DED4",
                            "#2F5C52", "#6BF5C5", "#F2E75A", "#122621", "#6BF5C5", "#5EEAD4", "#FF758F", false};
                [[fallthrough]];
            case ThemeMode::CrimsonHorus:
                if (theme == ThemeMode::CrimsonHorus)
                    return {"#260F21", "#381731", "#471E3F", "#3F1A37", "#FFF7FB", "#E6BFD8",
                            "#703561", "#FF85B3", "#FFE66D", "#2B1025", "#64F0C4", "#F472B6", "#FF6B8B", false};
                [[fallthrough]];
            case ThemeMode::PirateNight:
                if (theme == ThemeMode::PirateNight)
                    return {"#1A0518", "#270A2B", "#33103D", "#3D1549", "#FFF6E3", "#D9C0DC",
                            "#6A2C80", "#FFC61A", "#FF7A1A", "#1A0518", "#5CE6A8", "#7CC4FF", "#FF6480", false, "#C77DFF", "#1A0518", "#1A0518"};
                [[fallthrough]];
            case ThemeMode::PirateDay:
                if (theme == ThemeMode::PirateDay)
                    return {"#FFF8E8", "#FFFDF6", "#FFFDF6", "#FAEFD8", "#2A0A24", "#6E4A6B",
                            "#E8D6BC", "#B93E00", "#8F00C0", "#FFFFFF", "#187A45", "#1F66B5", "#C4203A", true, "#5B3FD0", "#FFFFFF", "#FFFFFF"};
                [[fallthrough]];
            case ThemeMode::DarkObsidian:
            default:
                return {"#121216", "#1A1A20", "#202028", "#26262F", "#ECECF2", "#A0A0B0",
                        "#30303A", "#F4F4FA", "#8B8BFF", "#0E0E14", "#4ADE80", "#60A5FA", "#F87171", false};
        }
    }

    // ==================== THEME SHARE CODES ====================
    static std::string export_theme_share_code_for_palette(const std::string& label, const ThemePalette& p) {
        auto nh = [](const std::string& hex, const char* def) {
            std::string clean = sanitize_hex_color(hex, def);
            return (!clean.empty() && clean[0] == '#') ? clean.substr(1) : clean;
        };
        std::ostringstream out;
        out << "PTHEME1:" << url_encode(sanitize_theme_label(label))
            << "|" << nh(p.bg, "#090B10")
            << "|" << nh(p.bar, "#11141C")
            << "|" << nh(p.panel, "#0D1017")
            << "|" << nh(p.card, "#131722")
            << "|" << nh(p.fg, "#FFFFFF")
            << "|" << nh(p.muted, "#B6BFCC")
            << "|" << nh(p.border, "#353E52")
            << "|" << nh(p.strong, "#FFFFFF")
            << "|" << nh(p.accent, "#FFD400")
            << "|" << nh(p.accent_fg, "#000000")
            << "|" << nh(p.ok, "#00E5A8")
            << "|" << nh(p.info, "#00D4FF")
            << "|" << nh(p.danger, "#FF4D4D")
            << "|" << (p.is_light ? "1" : "0");
        // 2.4+ optional tokens; old importers ignore extra fields.
        const ThemePalette d = with_derived_colors(p);
        out << "|" << nh(d.tor, "#A855F7") << "|" << nh(d.on_ok, "#FFFFFF") << "|" << nh(d.on_danger, "#FFFFFF");
        return out.str();
    }

    std::string export_theme_share_code() const {
        return export_theme_share_code_for_palette(theme_display_label(), palette());
    }

    std::string export_custom_theme_share_code() const {
        return export_theme_share_code_for_palette(custom_theme_label, custom_palette);
    }

    std::string export_preset_share_code(const std::string& key) const {
        UserConfig tmp = *this;
        tmp.set_theme_by_name(key);
        return tmp.export_theme_share_code();
    }

    std::string export_ptheme_text() const {
        const ThemePalette p = palette();
        std::ostringstream out;
        out << "# HorEYEuS Shared Theme (.ptheme) — by roman a. s. arco\n"
            << "name=" << sanitize_theme_label(theme_display_label()) << "\n"
            << "share_code=" << export_theme_share_code() << "\n"
            << "bg=" << p.bg << "\n"
            << "bar=" << p.bar << "\n"
            << "panel=" << p.panel << "\n"
            << "card=" << p.card << "\n"
            << "fg=" << p.fg << "\n"
            << "muted=" << p.muted << "\n"
            << "border=" << p.border << "\n"
            << "strong=" << p.strong << "\n"
            << "accent=" << p.accent << "\n"
            << "accent_fg=" << p.accent_fg << "\n"
            << "ok=" << p.ok << "\n"
            << "info=" << p.info << "\n"
            << "danger=" << p.danger << "\n"
            << "is_light=" << (p.is_light ? "1" : "0") << "\n"
            << "tor=" << p.tor << "\n"
            << "on_ok=" << p.on_ok << "\n"
            << "on_danger=" << p.on_danger << "\n";
        return out.str();
    }

    // ==================== IMPORT SHARED THEME ====================
    bool import_shared_theme(const std::string& raw, bool activate = true) {
        size_t ppos = raw.find("PTHEME1:");
        if (ppos != std::string::npos) {
            size_t end = ppos + 8;
            while (end < raw.size() && raw[end] != '\r' && raw[end] != '\n' &&
                   raw[end] != '"' && raw[end] != '\'' && raw[end] != '&' &&
                   !std::isspace(static_cast<unsigned char>(raw[end]))) {
                ++end;
            }
            std::string body = raw.substr(ppos + 8, end - (ppos + 8));
            std::vector<std::string> parts;
            std::istringstream ss(body);
            std::string tok;
            while (std::getline(ss, tok, '|')) parts.push_back(tok);
            if (parts.size() >= 15) {
                ThemePalette p;
                p.bg = sanitize_hex_color(parts[1], "#090B10");
                p.bar = sanitize_hex_color(parts[2], p.bg);
                p.panel = sanitize_hex_color(parts[3], p.bar);
                p.card = sanitize_hex_color(parts[4], p.bar);
                p.fg = sanitize_hex_color(parts[5], "#FFFFFF");
                p.muted = sanitize_hex_color(parts[6], "#B6BFCC");
                p.border = sanitize_hex_color(parts[7], "#353E52");
                p.strong = sanitize_hex_color(parts[8], p.fg);
                p.accent = sanitize_hex_color(parts[9], "#FFD400");
                p.accent_fg = sanitize_hex_color(parts[10], is_hex_light(p.accent) ? "#000000" : "#FFFFFF");
                p.ok = sanitize_hex_color(parts[11], "#00E5A8");
                p.info = sanitize_hex_color(parts[12], "#00D4FF");
                p.danger = sanitize_hex_color(parts[13], "#FF4D4D");
                p.is_light = (parts[14] == "1" || parts[14] == "true");
                if (parts.size() >= 16 && !parts[15].empty()) p.tor = sanitize_hex_color(parts[15], "");
                if (parts.size() >= 17 && !parts[16].empty()) p.on_ok = sanitize_hex_color(parts[16], "");
                if (parts.size() >= 18 && !parts[17].empty()) p.on_danger = sanitize_hex_color(parts[17], "");
                p = with_derived_colors(p);
                custom_theme_label = sanitize_theme_label(url_decode_simple(parts[0]));
                custom_palette = p;
                has_custom_theme = true;
                if (activate) theme = ThemeMode::CustomShared;
                return true;
            }
            if (parts.size() >= 8) {
                ThemePalette p;
                p.bg = sanitize_hex_color(parts[1], "#090B10");
                p.bar = sanitize_hex_color(parts[2], p.bg);
                p.fg = sanitize_hex_color(parts[3], "#FFFFFF");
                p.accent = sanitize_hex_color(parts[4], "#FFD400");
                p.ok = sanitize_hex_color(parts[5], "#00E5A8");
                p.danger = sanitize_hex_color(parts[6], "#FF4D4D");
                p.border = sanitize_hex_color(parts[7], "#353E52");
                p.is_light = is_hex_light(p.bg);
                p.panel = p.bar;
                p.card = p.bar;
                p.muted = p.is_light ? "#444B59" : "#B6BFCC";
                p.strong = p.fg;
                p.accent_fg = is_hex_light(p.accent) ? "#000000" : "#FFFFFF";
                p.info = p.accent;
                p = with_derived_colors(p);
                custom_theme_label = sanitize_theme_label(url_decode_simple(parts[0]));
                custom_palette = p;
                has_custom_theme = true;
                if (activate) theme = ThemeMode::CustomShared;
                return true;
            }
            return false;
        }

        // Parse .ptheme key=value lines or flat JSON {"name":...,"bg":"#..."}
        auto find_kv = [&](const std::string& key) -> std::string {
            std::string qk = "\"" + key + "\"";
            size_t jp = raw.find(qk);
            if (jp != std::string::npos) {
                size_t col = raw.find(':', jp + qk.size());
                if (col != std::string::npos) {
                    size_t i = col + 1;
                    while (i < raw.size() && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
                    if (i < raw.size() && raw[i] == '"') {
                        size_t j = raw.find('"', i + 1);
                        if (j != std::string::npos) return raw.substr(i + 1, j - i - 1);
                    } else if (i < raw.size()) {
                        size_t j = raw.find_first_of(",}\r\n", i);
                        return raw.substr(i, j == std::string::npos ? std::string::npos : j - i);
                    }
                }
            }
            std::istringstream ls(raw);
            std::string line;
            while (std::getline(ls, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty() || line[0] == '#' || line[0] == ';') continue;
                size_t eq = line.find('=');
                if (eq != std::string::npos && line.substr(0, eq) == key) return line.substr(eq + 1);
            }
            return {};
        };

        std::string bg_raw = find_kv("bg");
        std::string fg_raw = find_kv("fg");
        std::string acc_raw = find_kv("accent");
        if (bg_raw.empty() || (fg_raw.empty() && acc_raw.empty())) return false;

        ThemePalette p;
        p.bg = sanitize_hex_color(bg_raw, "#090B10");
        p.is_light = is_hex_light(p.bg);
        std::string il = find_kv("is_light");
        if (il == "1" || il == "true") p.is_light = true;
        else if (il == "0" || il == "false") p.is_light = false;
        p.bar = sanitize_hex_color(find_kv("bar"), p.bg);
        p.panel = sanitize_hex_color(find_kv("panel"), p.bar);
        p.card = sanitize_hex_color(find_kv("card"), p.bar);
        p.fg = sanitize_hex_color(fg_raw, p.is_light ? "#0A0A0A" : "#FFFFFF");
        p.muted = sanitize_hex_color(find_kv("muted"), p.is_light ? "#444B59" : "#B6BFCC");
        p.border = sanitize_hex_color(find_kv("border"), p.is_light ? "#1A1A1A" : "#353E52");
        p.strong = sanitize_hex_color(find_kv("strong"), p.fg);
        p.accent = sanitize_hex_color(acc_raw, "#FFD400");
        p.accent_fg = sanitize_hex_color(find_kv("accent_fg"), is_hex_light(p.accent) ? "#000000" : "#FFFFFF");
        p.ok = sanitize_hex_color(find_kv("ok"), p.is_light ? "#006B4B" : "#00E5A8");
        p.info = sanitize_hex_color(find_kv("info"), p.accent);
        p.danger = sanitize_hex_color(find_kv("danger"), "#FF4D4D");
        if (!find_kv("tor").empty()) p.tor = sanitize_hex_color(find_kv("tor"), "");
        if (!find_kv("on_ok").empty()) p.on_ok = sanitize_hex_color(find_kv("on_ok"), "");
        if (!find_kv("on_danger").empty()) p.on_danger = sanitize_hex_color(find_kv("on_danger"), "");
        p = with_derived_colors(p);

        std::string nm = find_kv("name");
        custom_theme_label = sanitize_theme_label(nm.empty() ? "Custom Shared" : nm);
        custom_palette = p;
        has_custom_theme = true;
        if (activate) theme = ThemeMode::CustomShared;
        return true;
    }

    // ==================== STARTUP, NEW TABS, SEARCH AND DOWNLOADS ====================
    // A custom search address: https, one %s for the words, nothing that could break out of a line or a URL.
    static bool valid_custom_search_url(const std::string& u) {
        if (u.size() > 300 || u.rfind("https://", 0) != 0 || u.size() < 12) return false;
        const size_t at = u.find("%s");
        if (at == std::string::npos || u.find("%s", at + 2) != std::string::npos) return false;
        const size_t host_end = u.find_first_of("/?#", 8);
        if (host_end == 8 || (host_end != std::string::npos && host_end > at)) return false;  // %s never in the host
        for (unsigned char c : u) if (c <= 0x20 || c >= 0x7F || c == '"' || c == '\'' || c == '<' || c == '>' || c == '\\') return false;
        return true;
    }
    // Paths as UTF-8 text. On Windows a path built from a plain std::string is read in the system code page, which
    // damages names such as "Stažené"; settings pages, config.ini and WebView2 all use UTF-8.
    static std::filesystem::path path_from_utf8(const std::string& s) {
        return std::filesystem::path(std::u8string(s.begin(), s.end()));
    }
    static std::string path_to_utf8(const std::filesystem::path& p) {
        const std::u8string u = p.u8string();
        return std::string(u.begin(), u.end());
    }
    // A download folder: an absolute path to a folder that exists.
    static bool valid_download_dir(const std::string& d) {
        if (d.empty() || d.size() > 1024 || d.find_first_of("\r\n") != std::string::npos) return false;
        std::error_code ec;
        const std::filesystem::path p = path_from_utf8(d);
        return p.is_absolute() && std::filesystem::is_directory(p, ec);
    }
    // Folder new downloads go to: the chosen one while it still exists, else the system Downloads folder.
    std::filesystem::path download_folder(const std::filesystem::path& system_default) const {
        return valid_download_dir(download_dir) ? path_from_utf8(download_dir) : system_default;
    }
    // Address a new tab opens.
    std::string new_tab_url() const {
        if (new_tab_page == "blank") return "about:blank";
        if (new_tab_page == "homepage" && !homepage.empty()) return homepage;
        return "horeyeus://home/";
    }
    // The start page picture, saved as a data: address by Settings -> Start page.
    static std::string home_background_path() {
        return (std::filesystem::path(data_root_dir()) / "home-background.txt").string();
    }
    // Start page artwork: one of the scene pictures in page_art.hpp (scene/<name>), or "" for none.
    static bool valid_home_art(const std::string& v) {
        return v == "orbit" || v == "daydream" || v == "tidal" || v == "eclipse" || v == "sunrise";
    }
    // The logos offered in Settings -> Appearance -> Logo, in tile order: id and name.
    static const std::vector<std::pair<std::string, std::string>>& brand_logos() {
        static const std::vector<std::pair<std::string, std::string>> list = {
            {"classic", "Classic"}, {"eye", "Eye and key"}, {"pirate", "Pirate"}, {"pirate_deluxe", "Pirate, detailed"}};
        return list;
    }
    static bool valid_brand_logo(const std::string& v) {
        for (const auto& [id, name] : brand_logos()) if (id == v) return true;
        return false;
    }
    // Longest saved picture, as data: address text (about 600 KB of picture). It must fit one page message
    // (page_actions::kMaxMessageChars) and, inside the start page, WebView2's NavigateToString limit of 2 MB UTF-16.
    static constexpr std::size_t kMaxBackgroundText = 800000;
    // A data: address of a PNG, JPEG, WebP or GIF picture, base64 only. Settings shrinks larger pictures first.
    static bool valid_background_image(const std::string& data_url) {
        if (data_url.size() > kMaxBackgroundText) return false;
        static const char* kTypes[] = {"data:image/png;base64,", "data:image/jpeg;base64,", "data:image/webp;base64,", "data:image/gif;base64,"};
        size_t head = 0;
        for (const char* t : kTypes) if (data_url.rfind(t, 0) == 0) head = std::string(t).size();
        if (head == 0 || data_url.size() == head) return false;
        return std::all_of(data_url.begin() + static_cast<std::ptrdiff_t>(head), data_url.end(),
                           [](unsigned char c) { return std::isalnum(c) || c == '+' || c == '/' || c == '='; });
    }
    static std::string load_background_image(const std::string& path) {
        std::error_code ec;
        if (std::filesystem::file_size(path, ec) > kMaxBackgroundText || ec) return {};
        std::ifstream in(path, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return valid_background_image(text) ? text : std::string();
    }

    // ==================== SEARCH URL, CONFIG IMPORT AND EXPORT ====================
    std::string search_url_for(const std::string& encoded_query) const {
        if (search_engine == "custom" && valid_custom_search_url(custom_search_url)) {
            std::string u = custom_search_url;
            return u.replace(u.find("%s"), 2, encoded_query);
        }
        if (search_engine == "wikipedia" || search_engine == "wiki") {
            return "https://en.wikipedia.org/w/index.php?search=" + encoded_query;
        }
        if (search_engine == "scholar") {
            return "https://scholar.google.com/scholar?q=" + encoded_query;
        }
        if (search_engine == "brave") {
            return "https://search.brave.com/search?q=" + encoded_query;
        }
        if (search_engine == "startpage") {
            return "https://www.startpage.com/sp/search?query=" + encoded_query;
        }
        return "https://duckduckgo.com/?q=" + encoded_query;
    }

    void import_config_text(const std::string& text) {
        std::istringstream in(text);
        std::string line;
        beta.begin_import();
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            if (k.rfind("beta_", 0) == 0) { beta.import_kv(k, v); continue; }
            if (k == "custom_theme_code" && !v.empty()) import_shared_theme(v, false);
            else if (k == "theme") set_theme_by_name(v);
            else if (k == "search_engine" && !v.empty()) search_engine = v;
            else if (k == "default_zoom") {
                try {
                    double z = std::stod(v);
                    if (std::isfinite(z) && z >= 0.5 && z <= 2.5) default_zoom = z;
                    else default_zoom = 1.0;
                } catch (...) {
                    default_zoom = 1.0;
                }
            } else if (k == "strict_tracker_block_on_start") {
                strict_tracker_block_on_start = (v == "1" || v == "true");
            } else if (k == "allow_popups") {
                allow_popups = (v == "1" || v == "true");
            } else if (k == "theme_follows_reskin") {
                theme_follows_reskin = !(v == "0" || v == "false" || v == "off");
            } else if (k == "home_show_greeting") {
                home_show_greeting = !(v == "0" || v == "false" || v == "off");
            } else if (k == "home_show_sites") {
                home_show_sites = !(v == "0" || v == "false" || v == "off");
            } else if (k == "home_show_tools") {
                home_show_tools = !(v == "0" || v == "false" || v == "off");
            } else if (k == "home_show_driftline") {
                home_show_driftline = !(v == "0" || v == "false" || v == "off");
            } else if (k == "home_background") {
                home_background = (v.size() == 7 && v[0] == '#') ? sanitize_hex_color(v, "") : "";
            } else if (k == "home_background_image") {
                home_background_image = (v == "1" || v == "true" || v == "on");
            } else if (k == "home_art") {
                home_art = valid_home_art(v) ? v : "";
            } else if (k == "brand_logo") {
                brand_logo = valid_brand_logo(v) ? v : "classic";
            } else if (k == "page_font") {
                page_font = (v == "system" || v == "serif" || v == "mono" || v == "rounded") ? v : "default";
            } else if (k == "page_text_size") {
                try { page_text_size = std::clamp(std::stoi(v), 80, 150); } catch (...) { page_text_size = 100; }
            } else if (k == "page_animations") {
                page_animations = !(v == "0" || v == "false" || v == "off");
            } else if (k == "restore_tabs") {
                restore_tabs = (v == "1" || v == "true" || v == "on");
            } else if (k == "new_tab_page") {
                new_tab_page = (v == "blank" || v == "homepage") ? v : "home";
            } else if (k == "custom_search_url") {
                custom_search_url = valid_custom_search_url(v) ? v : "";
            } else if (k == "download_dir") {
                download_dir = valid_download_dir(v) ? v : "";
            } else if (k == "corner_style") {
                corner_style = (v == "square" || v == "round" || v == "angle-s" || v == "angle-l") ? v : "round";
            } else if (k == "ui_language") {
                ui_language = (v == "fr" || v == "de" || v == "ru" || v == "es" || v == "zh") ? v : "en";
            } else if (k == "vim_mode_enabled") {
                vim_mode_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "hardware_acceleration") {
                hardware_acceleration = (v == "1" || v == "true" || v == "on");
            } else if (k == "strip_tracking_params") {
                strip_tracking_params = (v == "1" || v == "true" || v == "on");
            } else if (k == "auto_fullscreen_videos") {
                auto_fullscreen_videos = (v == "1" || v == "true" || v == "on");
            } else if (k == "smooth_media_playback") {
                smooth_media_playback = (v == "1" || v == "true" || v == "on");
            } else if (k == "password_manager_enabled") {
                password_manager_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "engagement_badges_enabled") {
                engagement_badges_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "ai_mode") {
                ai_mode = (v == "local" || v == "sub" || v == "byok") ? v : "off";
            } else if (k == "ai_onboarded_version") {
                ai_onboarded_version = v.substr(0, 32);
            } else if (k == "ai_local_model") {
                ai_local_model = (v == "qwen2.5:1.5b" || v == "qwen2.5:3b" || v == "qwen2.5:7b" || v == "qwen2.5:14b") ? v : "";
            } else if (k == "ai_idle_unload_min") {
                try { ai_idle_unload_min = std::clamp(std::stoi(v), 1, 240); } catch (...) {}
            } else if (k == "debug_logs_enabled") {
                debug_logs_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "suggestion_animation_enabled") {
                suggestion_animation_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "web_suggestions_enabled") {
                web_suggestions_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "linux_window_buttons") {
                linux_window_buttons = (v == "1" || v == "true" || v == "on");
            } else if (k == "bookmarks_bar_enabled") {
                bookmarks_bar_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "tab_min_size") {
                set_tab_min_size(v);
            } else if (k == "tab_close_button") {
                set_tab_close_button(v);
            } else if (k == "tab_drag_mode") {
                set_tab_drag_mode(v);
            } else if (k == "auto_update_enabled") {
                auto_update_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "update_manifest_url" && !v.empty()) {
                v = migrate_legacy_url(v);
                if (v.rfind("https://", 0) == 0) update_manifest_url = v;
            } else if (k == "homepage" && !v.empty()) {
                homepage = migrate_legacy_url(v);
            } else if (k == "extensions_store_url" && !v.empty()) {
                extensions_store_url = migrate_legacy_url(v);
            } else if (k == "forum_url" && !v.empty()) {
                forum_url = migrate_legacy_url(v);
            } else if (k == "ui_scale") {
                try { set_ui_scale(std::stod(v)); } catch (...) {}
            } else if (k == "tor_socks_port") {
                try {
                    int port = std::stoi(v);
                    if (port > 0 && port <= 65535) tor_socks_port = port;
                } catch (...) {}
            }
        }
        // A replaced reskin still showing its own old colours moves to the new reskin's colours. Colours the
        // user picked separately stay.
        if (!beta.replaced_theme.empty() && theme_follows_reskin && theme == ThemeMode::CustomShared &&
            has_custom_theme && custom_theme_label == beta.replaced_theme) {
            import_shared_theme(beta::preset_theme_code(beta.preset), true);
        }
    }

    std::string export_config_text() const {
        std::ostringstream out;
        out << "# HorEYEuS BASE Config Export (by roman a. s. arco)\n";
        if (has_custom_theme) out << "custom_theme_code=" << export_custom_theme_share_code() << "\n";
        out << "theme=" << theme_name() << "\n"
            << "search_engine=" << search_engine << "\n"
            << "default_zoom=" << default_zoom << "\n"
            << "strict_tracker_block_on_start=" << (strict_tracker_block_on_start ? "1" : "0") << "\n"
            << "allow_popups=" << (allow_popups ? "1" : "0") << "\n"
            << "vim_mode_enabled=" << (vim_mode_enabled ? "1" : "0") << "\n"
            << "ui_language=" << ui_language << "\n"
            << "home_show_greeting=" << (home_show_greeting ? "1" : "0") << "\n"
            << "home_show_sites=" << (home_show_sites ? "1" : "0") << "\n"
            << "home_show_tools=" << (home_show_tools ? "1" : "0") << "\n"
            << "home_show_driftline=" << (home_show_driftline ? "1" : "0") << "\n"
            << "home_background=" << home_background << "\n"
            << "home_background_image=" << (home_background_image ? "1" : "0") << "\n"
            << "home_art=" << home_art << "\n"
            << "brand_logo=" << brand_logo << "\n"
            << "page_font=" << page_font << "\n"
            << "page_text_size=" << page_text_size << "\n"
            << "page_animations=" << (page_animations ? "1" : "0") << "\n"
            << "restore_tabs=" << (restore_tabs ? "1" : "0") << "\n"
            << "new_tab_page=" << new_tab_page << "\n"
            << "custom_search_url=" << custom_search_url << "\n"
            << "download_dir=" << download_dir << "\n"
            << "corner_style=" << corner_style << "\n"
            << "theme_follows_reskin=" << (theme_follows_reskin ? "1" : "0") << "\n"
            << "hardware_acceleration=" << (hardware_acceleration ? "1" : "0") << "\n"
            << "strip_tracking_params=" << (strip_tracking_params ? "1" : "0") << "\n"
            << "auto_fullscreen_videos=" << (auto_fullscreen_videos ? "1" : "0") << "\n"
            << "smooth_media_playback=" << (smooth_media_playback ? "1" : "0") << "\n"
            << "auto_update_enabled=" << (auto_update_enabled ? "1" : "0") << "\n"
            << "password_manager_enabled=" << (password_manager_enabled ? "1" : "0") << "\n"
            << "engagement_badges_enabled=" << (engagement_badges_enabled ? "1" : "0") << "\n"
            << "ai_mode=" << ai_mode << "\n"
            << "ai_onboarded_version=" << ai_onboarded_version << "\n"
            << "ai_local_model=" << ai_local_model << "\n"
            << "ai_idle_unload_min=" << ai_idle_unload_min << "\n"
            << "debug_logs_enabled=" << (debug_logs_enabled ? "1" : "0") << "\n"
            << "suggestion_animation_enabled=" << (suggestion_animation_enabled ? "1" : "0") << "\n"
            << "web_suggestions_enabled=" << (web_suggestions_enabled ? "1" : "0") << "\n"
            << "linux_window_buttons=" << (linux_window_buttons ? "1" : "0") << "\n"
            << "bookmarks_bar_enabled=" << (bookmarks_bar_enabled ? "1" : "0") << "\n"
            << "tab_min_size=" << tab_min_size << "\n"
            << "tab_close_button=" << tab_close_button << "\n"
            << "tab_drag_mode=" << tab_drag_mode << "\n"
            << "update_manifest_url=" << update_manifest_url << "\n"
            << "homepage=" << homepage << "\n"
            << "extensions_store_url=" << extensions_store_url << "\n"
            << "forum_url=" << forum_url << "\n"
            << "ui_scale=" << ui_scale << "\n"
            << "tor_socks_port=" << tor_socks_port << "\n"
            << beta.export_text();
        return out.str();
    }

    std::string export_config_to_file(const std::string& override_dir = "") const {
        std::error_code ec;
        std::filesystem::path dir = override_dir.empty()
            ? (std::filesystem::path(data_root_dir()) / "exports")
            : std::filesystem::path(override_dir);
        std::filesystem::create_directories(dir, ec);
        std::filesystem::path out_path = dir / ("horeyeus-base-config-" + std::to_string(static_cast<long long>(std::time(nullptr))) + ".ini");
        std::ofstream out(out_path, std::ios::trunc);
        out << export_config_text();
        return out_path.string();
    }

    // ==================== LOAD AND SAVE ====================
    void load(const std::string& override_path = "") {
        std::string p = override_path.empty() ? config_path() : override_path;
        std::ifstream in(p);
        if (!in) return;
        std::ostringstream ss;
        ss << in.rdbuf();
        import_config_text(ss.str());
    }

    void save(const std::string& override_path = "") const {
        std::string p = override_path.empty() ? config_path() : override_path;
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(p).parent_path(), ec);
        std::ofstream out(p, std::ios::trunc);
        if (has_custom_theme) out << "custom_theme_code=" << export_custom_theme_share_code() << "\n";
        out << "theme=" << theme_name() << "\n"
            << "search_engine=" << search_engine << "\n"
            << "default_zoom=" << default_zoom << "\n"
            << "strict_tracker_block_on_start=" << (strict_tracker_block_on_start ? "1" : "0") << "\n"
            << "allow_popups=" << (allow_popups ? "1" : "0") << "\n"
            << "vim_mode_enabled=" << (vim_mode_enabled ? "1" : "0") << "\n"
            << "ui_language=" << ui_language << "\n"
            << "home_show_greeting=" << (home_show_greeting ? "1" : "0") << "\n"
            << "home_show_sites=" << (home_show_sites ? "1" : "0") << "\n"
            << "home_show_tools=" << (home_show_tools ? "1" : "0") << "\n"
            << "home_show_driftline=" << (home_show_driftline ? "1" : "0") << "\n"
            << "home_background=" << home_background << "\n"
            << "home_background_image=" << (home_background_image ? "1" : "0") << "\n"
            << "home_art=" << home_art << "\n"
            << "brand_logo=" << brand_logo << "\n"
            << "page_font=" << page_font << "\n"
            << "page_text_size=" << page_text_size << "\n"
            << "page_animations=" << (page_animations ? "1" : "0") << "\n"
            << "restore_tabs=" << (restore_tabs ? "1" : "0") << "\n"
            << "new_tab_page=" << new_tab_page << "\n"
            << "custom_search_url=" << custom_search_url << "\n"
            << "download_dir=" << download_dir << "\n"
            << "corner_style=" << corner_style << "\n"
            << "theme_follows_reskin=" << (theme_follows_reskin ? "1" : "0") << "\n"
            << "hardware_acceleration=" << (hardware_acceleration ? "1" : "0") << "\n"
            << "strip_tracking_params=" << (strip_tracking_params ? "1" : "0") << "\n"
            << "auto_fullscreen_videos=" << (auto_fullscreen_videos ? "1" : "0") << "\n"
            << "smooth_media_playback=" << (smooth_media_playback ? "1" : "0") << "\n"
            << "auto_update_enabled=" << (auto_update_enabled ? "1" : "0") << "\n"
            << "password_manager_enabled=" << (password_manager_enabled ? "1" : "0") << "\n"
            << "engagement_badges_enabled=" << (engagement_badges_enabled ? "1" : "0") << "\n"
            << "ai_mode=" << ai_mode << "\n"
            << "ai_onboarded_version=" << ai_onboarded_version << "\n"
            << "ai_local_model=" << ai_local_model << "\n"
            << "ai_idle_unload_min=" << ai_idle_unload_min << "\n"
            << "debug_logs_enabled=" << (debug_logs_enabled ? "1" : "0") << "\n"
            << "suggestion_animation_enabled=" << (suggestion_animation_enabled ? "1" : "0") << "\n"
            << "web_suggestions_enabled=" << (web_suggestions_enabled ? "1" : "0") << "\n"
            << "linux_window_buttons=" << (linux_window_buttons ? "1" : "0") << "\n"
            << "bookmarks_bar_enabled=" << (bookmarks_bar_enabled ? "1" : "0") << "\n"
            << "tab_min_size=" << tab_min_size << "\n"
            << "tab_close_button=" << tab_close_button << "\n"
            << "tab_drag_mode=" << tab_drag_mode << "\n"
            << "update_manifest_url=" << update_manifest_url << "\n"
            << "homepage=" << homepage << "\n"
            << "extensions_store_url=" << extensions_store_url << "\n"
            << "forum_url=" << forum_url << "\n"
            << "ui_scale=" << ui_scale << "\n"
            << "tor_socks_port=" << tor_socks_port << "\n"
            << beta.export_text();
    }
};

// ==================== DOWNLOADS AND ACCOUNT SESSION ====================
struct DownloadItemInfo {
    uint64_t id = 0;
    std::string filename;
    std::string url;
    std::string dest_path;
    std::string status = "downloading";
    double progress = 0.0;
    uint64_t bytes = 0;
};

struct AccountSession {
    std::string username;
    std::string token;
    int karma = 0;
    std::string api_origin = kDefaultOrigin;
    bool is_signed_in() const { return !username.empty() && !token.empty(); }
};

inline std::string account_session_path(const std::string& data_dir = UserConfig::data_root_dir()) {
    return (std::filesystem::path(data_dir) / "account.ini").string();
}

inline AccountSession load_account_session(const std::string& data_dir = UserConfig::data_root_dir()) {
    AccountSession acc;
    std::ifstream in(account_session_path(data_dir));
    if (!in) return acc;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "username") acc.username = v;
        else if (k == "token") acc.token = v;
        else if (k == "karma") {
            try { acc.karma = std::stoi(v); } catch (...) {}
        } else if (k == "api_origin" && !v.empty()) {
            acc.api_origin = migrate_legacy_url(v);
        }
    }
    return acc;
}

// ==================== LEGACY DATA DIR MIGRATION ====================
// One-time copy of a legacy "prowseir-base" data directory into the current one, so users of
// pre-rename builds keep bookmarks, settings, notes, saved sites, extensions and their account.
// Only runs when the current directory does not exist yet. The legacy directory is left intact.
// The old auto-updater payload (app/, staging, backup, installed version) is skipped so the new
// launcher fetches a fresh build. Returns true when a migration happened.
inline bool migrate_legacy_data_dir(const std::string& new_dir = UserConfig::data_root_dir(),
                                    const std::string& old_dir = platform::user_data_dir(kLegacyDataDirName)) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (new_dir.empty() || old_dir.empty() || fs::path(new_dir) == fs::path(old_dir)) return false;
    if (fs::exists(new_dir, ec) || !fs::is_directory(old_dir, ec)) return false;

    static const char* const kSkip[] = {"app", "app.staging", "app.backup", "installed_version.ini"};
    const fs::path staging = fs::path(new_dir + ".migrating-" + std::to_string(platform::current_pid()));
    fs::remove_all(staging, ec);
    ec.clear();
    fs::create_directories(staging, ec);
    if (ec) return false;

    bool ok = true;
    for (fs::directory_iterator it(old_dir, ec), end; ok && !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (std::find(std::begin(kSkip), std::end(kSkip), name) != std::end(kSkip)) continue;
        std::error_code cec;
        fs::copy(it->path(), staging / name, fs::copy_options::recursive | fs::copy_options::copy_symlinks, cec);
        if (cec) ok = false;
    }
    if (ec) ok = false;
    if (ok) {
        fs::rename(staging, new_dir, ec);  // atomic; loses cleanly if another process won the race
        ok = !ec;
    }
    if (!ok) {
        std::error_code rec;
        fs::remove_all(staging, rec);
        return false;
    }
#if !defined(_WIN32)
    fs::permissions(fs::path(new_dir) / "account.ini", fs::perms::owner_read | fs::perms::owner_write,
                    fs::perm_options::replace, ec);
#endif
    return true;
}

inline bool save_account_session(const AccountSession& acc, const std::string& data_dir = UserConfig::data_root_dir()) {
    std::error_code ec;
    const std::filesystem::path path(account_session_path(data_dir));
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;
    out << "# HorEYEuS Unified Project Account (strictly excluded from config exports)\n"
        << "username=" << acc.username << "\n"
        << "token=" << acc.token << "\n"
        << "karma=" << acc.karma << "\n"
        << "api_origin=" << acc.api_origin << "\n";
    out.close();
#if !defined(_WIN32)
    std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ec);
#endif
    return true;
}

inline void clear_account_session(const std::string& data_dir = UserConfig::data_root_dir()) {
    std::error_code ec;
    std::filesystem::remove(account_session_path(data_dir), ec);
}

} // namespace horeyeus
