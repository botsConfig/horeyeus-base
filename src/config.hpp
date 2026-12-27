#pragma once
// Settings model for the browser: UserConfig (config.ini, themes, share codes), account session and legacy data migration.

#include "platform.hpp"
#include "beta_layouts.hpp"
#include "history_keep.hpp"
#include "legacy_names.hpp"
#include "permission_defaults.hpp"
#include "reader_look.hpp"
#include "release_info.hpp"
#include "tab_order.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace horeyeus {

// ==================== LEGACY COMPATIBILITY (PRE-RENAME) ====================
// Builds released before the 2026-11 rename stored user data under "prowseir-base" and pointed at the old Worker
// origin; the internal address schemes of older builds are listed in legacy_names.hpp. Carry that state forward.
inline constexpr const char* kDefaultOrigin = "https://horeyeus.com";
inline constexpr const char* kLegacyOrigin = "https://prowseir.prowseir.workers.dev";
inline constexpr const char* kLegacyDataDirName = "prowseir-base";
// The profile folder under the user's data directory, and the older ones, newest first.
inline constexpr const char* kDataDirName = "perow";
inline constexpr const char* kLegacyDataDirNames[] = {"horeyeus-base", kLegacyDataDirName};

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
    return migrate_legacy_scheme(v);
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
    bool allow_popups = true;  // the saved setting; "Block pop-up windows" in Settings is its opposite (see block_popups())
    bool block_popups() const { return !allow_popups; }
    void set_block_popups(bool on) { allow_popups = !on; }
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
    std::string ai_autoopen_shown;      // [fix3] 8: AI options revision whose page was opened by itself at start-up (once per revision; "" = never)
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
    std::string tab_links_open = "beside";   // beside | end: where a tab opened from a page stands (tab_order.hpp)
    std::string tab_after_close = "opener";  // opener | recent | next: which tab comes up after closing the shown one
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
    std::string homepage = "perow://home/";
    std::string extensions_store_url = std::string(kDefaultOrigin) + "/extensions";
    std::string forum_url = std::string(kDefaultOrigin) + "/forum";
    std::string update_manifest_url = std::string(kDefaultOrigin) + "/api/releases";

    // Opt-In Privacy Suite (Collapsed into Free Base — ALL OFF / 100% by default, 1-click toggleable)
    double ui_scale = 1.0;
    // The three switches and ui_scale below are saved in config.ini and kept across restarts.
    bool isolate_tabs = false;
    bool tor_whole_browser = false;
    bool js_blocker_enabled = false;
    std::string permission_defaults;  // kinds refused for every site without asking; "" = ask for everything
    int tor_socks_port = 9050;

    // Friendlier defaults and start page tidy-up
    bool confirm_close_tabs = true;   // ask before closing a window that has several tabs
    bool force_dark_web = false;      // experimental: draw websites dark (Settings -> Tabs and browsing)
    std::string hidden_top_sites;     // start page tiles the user removed: lower-case hosts, one per line (no www.)
    std::string home_pins;            // the user's own start page tiles, one per line: address TAB name (start_tiles.hpp)
    std::string home_sites = "bookmarks";  // what fills the other tiles: bookmarks | visited | own (top_sites.hpp)
    int home_sites_count = 8;              // how many tiles: 4, 8, 12 or 16
    bool show_tips = true;            // one short tip under the start page search box; "Hide tips" turns it off
    std::string hidden_home_cards;    // start page cards the user hid with "Hide this card": ids tools, driftline, progress, extensions; comma list
    std::string release_seen;         // the beta release whose news the user has seen (whats_new.hpp); "" = none
    std::string search_keywords;      // address-bar search keywords; "" = built-in defaults. Opaque, single-line-safe text
    bool clear_cookies_on_exit = false;   // delete cookies when PEROW closes, except for cookie_keep_sites (off by default)
    std::string cookie_keep_sites;        // hosts whose cookies stay (and their subdomains): lower-case, comma separated, "" = none
    std::string email_links = "program";  // where email links open: program | gmail | custom (external_links.hpp)
    std::string email_links_url;          // the web mail address for "custom" (rule of the custom search address)
    bool mouse_gestures = false;      // hold the right button and drag: left back, right forward, up then down reload, down then right close tab (off by default)
    int unload_idle_tabs_minutes = 0; // memory saver: 0 = off, else 15, 30 or 60 minutes of not being used before a background tab is unloaded
    std::string bookmarks_bar_mode = "never";   // always | new_tab_only | never. Source of truth with bookmarks_bar_enabled (see bookmarks_bar_mode_effective)
    int min_font_size = 0;            // smallest text size on websites in px: 0 = off, otherwise 9..24 (Settings -> Appearance -> Text and motion)
    bool smooth_scrolling = true;     // animated scrolling in web pages (Settings -> Tabs and browsing -> Media); applies webkit enable-smooth-scrolling
    int reader_size = 2, reader_width = 2;    // Reader mode: steps 0..4 (reader_look.hpp), Settings -> Tabs and browsing
    std::string reader_font = "serif";        // serif | sans | mono
    std::string reader_colors = "auto";       // auto | light | sepia | dark
    bool autofill_enabled = false;    // offer "Fill address" on forms (Settings -> Writing); off by default
    std::string autofill_profile;     // the saved address as one JSON object (the passwords page, Addresses); "" = none
    bool adblock_enabled = false;     // block ads and trackers with the filter list below (never downloads a list itself)
    std::string filter_list_path;     // "" or the absolute path of an EasyList-format file the user downloaded
    bool spell_check = true;                  // check spelling in text fields with dictionaries installed on this computer
    std::string spell_check_languages;        // "" = the interface language; else a comma list like "en_US,de_DE" (see sanitize_spell_languages)
    std::string startup_url;          // "" = the usual start; else an http, https or perow:// address opened at start-up
    std::string startup_pages;        // pages opened at start-up, one address per line (startup_pages.hpp); "" = startup_url
    bool ask_download_location = false; // ask where to save each download (Settings -> General)
    bool remember_downloads = false;    // keep the downloads list after closing (download_log.hpp)
    std::string history_keep = "session";  // how long visited addresses stay on disk (history_keep.hpp)
    // key -> value as this window last read or wrote it in config.ini (see save); nothing before the first load or save
    mutable std::map<std::string, std::string> synced_;
    mutable bool has_synced_ = false;

    // Developer beta layouts (HOREYEUS_DEV=1 only; see beta_layouts.hpp)
    beta::Layout beta;

    // ==================== SESSION, PATHS AND SCALE ====================
    // Called once at start-up. The isolate / Tor / JavaScript-blocker switches and ui_scale are saved settings now and
    // stay as they were; this only makes sure a hand-edited ui_scale is usable (0.75..2.0, 1.0 when not a number).
    void reset_session_privacy_controls() {
        if (!std::isfinite(ui_scale)) ui_scale = 1.0;
        ui_scale = std::clamp(ui_scale, 0.75, 2.0);
    }

    // Address allowed for startup_url: http, https or perow:// only, one line, no spaces or quote characters.
    static bool valid_startup_url(const std::string& u) {
        if (u.empty() || u.size() > 2000) return false;
        const bool ok = u.rfind("https://", 0) == 0 || u.rfind("http://", 0) == 0 || u.rfind("perow://", 0) == 0;
        if (!ok) return false;
        const size_t scheme_end = u.find("://") + 3;
        if (scheme_end >= u.size()) return false;  // no host or page after the scheme
        for (unsigned char c : u) if (c <= 0x20 || c >= 0x7F || c == '"' || c == '\'' || c == '<' || c == '>' || c == '\\') return false;
        return true;
    }

    // "en_us, DE-de,,xx" -> "en_US,de_DE": a language is 2-3 letters, optionally "_" or "-" and a 2-letter region. Anything else is dropped,
    // repeats are dropped, at most 8 remain. Empty result means "use the interface language".
    static std::string sanitize_spell_languages(const std::string& raw) {
        std::vector<std::string> out;
        std::string cur;
        auto flush = [&]() {
            std::string s;
            for (unsigned char c : cur) if (!std::isspace(c)) s.push_back(static_cast<char>(c));
            cur.clear();
            if (s.empty()) return;
            const size_t sep = s.find_first_of("_-");
            const std::string lang = sep == std::string::npos ? s : s.substr(0, sep);
            const std::string region = sep == std::string::npos ? std::string() : s.substr(sep + 1);
            if (lang.size() < 2 || lang.size() > 3 || (sep != std::string::npos && region.size() != 2)) return;
            for (unsigned char c : lang) if (!std::isalpha(c)) return;
            for (unsigned char c : region) if (!std::isalpha(c)) return;
            std::string norm;
            for (unsigned char c : lang) norm.push_back(static_cast<char>(std::tolower(c)));
            if (!region.empty()) {
                norm.push_back('_');
                for (unsigned char c : region) norm.push_back(static_cast<char>(std::toupper(c)));
            }
            if (std::find(out.begin(), out.end(), norm) == out.end() && out.size() < 8) out.push_back(norm);
        };
        for (char c : raw) { if (c == ',') flush(); else cur.push_back(c); }
        flush();
        std::string joined;
        for (const auto& l : out) joined += (joined.empty() ? "" : ",") + l;
        return joined;
    }
    // Codes the spell checker should load: the saved list, or the interface language (en -> en_US).
    std::vector<std::string> spell_check_language_list() const {
        std::vector<std::string> out;
        const std::string list = sanitize_spell_languages(spell_check_languages);
        if (list.empty()) {
            static const std::pair<const char*, const char*> kDefault[] = {{"en", "en_US"}, {"fr", "fr_FR"}, {"de", "de_DE"}, {"ru", "ru_RU"}, {"es", "es_ES"}, {"zh", "en_US"}};
            std::string code = "en_US";
            for (const auto& [l, c] : kDefault) if (ui_language == l) code = c;
            out.push_back(code);
            return out;
        }
        std::istringstream in(list);
        std::string item;
        while (std::getline(in, item, ',')) out.push_back(item);
        return out;
    }

    // A path the filter-list setting accepts: absolute, one line, no control characters. The file need not exist yet
    // (it may sit on a drive that is not mounted); use filter_list_file_exists() before reading it.
    static bool valid_filter_list_path(const std::string& p) {
        if (p.empty() || p.size() > 1024) return false;
        for (unsigned char c : p) if (c < 0x20 || c == 0x7F) return false;
        return path_from_utf8(p).is_absolute();
    }
    bool filter_list_file_exists() const {
        std::error_code ec;
        return valid_filter_list_path(filter_list_path) && std::filesystem::is_regular_file(path_from_utf8(filter_list_path), ec);
    }

    static constexpr size_t kMaxAutofillProfile = 8192;
    // "" (no address) or a one-line JSON object text. Only the shape is checked here; the page and the filler read the fields.
    static bool valid_autofill_profile(const std::string& s) {
        if (s.empty()) return true;
        if (s.size() > kMaxAutofillProfile || s.front() != '{' || s.back() != '}') return false;
        for (unsigned char c : s) if (c < 0x20 || c == 0x7F) return false;
        return true;
    }

    // 0 (off) or 9..24: anything under 1 is off, 1..8 becomes 9, above 24 becomes 24.
    static int clamp_min_font_size(long long n) {
        if (n < 1) return 0;
        return static_cast<int>(std::clamp<long long>(n, 9, 24));
    }

    static bool valid_bookmarks_bar_mode(const std::string& m) { return m == "always" || m == "new_tab_only" || m == "never"; }
    // What the bar does now. The older boolean bookmarks_bar_enabled (Ctrl+Shift+B, cfg_bmbar) still means "always on": when it is set the
    // bar is always shown; when it is clear the saved mode only counts if it is new_tab_only.
    std::string bookmarks_bar_mode_effective() const {
        if (bookmarks_bar_enabled) return "always";
        return bookmarks_bar_mode == "new_tab_only" ? "new_tab_only" : "never";
    }
    // False (nothing changes) for an unknown mode. Keeps the boolean in step: it is true only for "always".
    bool set_bookmarks_bar_mode(const std::string& m) {
        if (!valid_bookmarks_bar_mode(m)) return false;
        bookmarks_bar_mode = m;
        bookmarks_bar_enabled = (m == "always");
        return true;
    }

    static bool valid_unload_idle_minutes(long long n) { return n == 0 || n == 15 || n == 30 || n == 60; }

    static constexpr size_t kMaxCookieKeepSites = 100;
    // "A.com, www.b.org;c.net d.io" -> "a.com,b.org,c.net,d.io": hosts only, repeats and bad entries dropped, at most kMaxCookieKeepSites.
    static std::string sanitize_cookie_keep_sites(const std::string& raw) {
        std::vector<std::string> hosts;
        std::string cur;
        auto flush = [&]() {
            if (cur.empty()) return;
            const std::string h = normalize_top_site_host(cur);
            cur.clear();
            if (!h.empty() && h.find('.') != std::string::npos && hosts.size() < kMaxCookieKeepSites && std::find(hosts.begin(), hosts.end(), h) == hosts.end()) hosts.push_back(h);
        };
        for (char c : raw) {
            if (c == ',' || c == ';' || c == '\n' || c == '\r' || c == ' ' || c == '\t') flush();
            else cur.push_back(c);
        }
        flush();
        std::string out;
        for (const auto& h : hosts) out += (out.empty() ? "" : ",") + h;
        return out;
    }
    // True when the cookies of this host (or its parent domain) should survive the clean-up at exit.
    bool keeps_cookies_for(const std::string& host) const {
        const std::string h = normalize_top_site_host(host);
        if (h.empty()) return false;
        std::istringstream in(sanitize_cookie_keep_sites(cookie_keep_sites));
        std::string k;
        while (std::getline(in, k, ',')) if (h == k || (h.size() > k.size() && h.compare(h.size() - k.size() - 1, std::string::npos, "." + k) == 0)) return true;
        return false;
    }

    // Settings -> Advanced -> "Reset settings to defaults": every config.ini value goes back to its default.
    // Kept: the per-run bridge token, the first-run flag, the installed reskins and the reskin vote bookkeeping (these are
    // not settings). Bookmarks, history, passwords and extensions live in other files and are not touched. The caller
    // saves the result and re-applies what is live (theme, zoom, language, tabs).
    void reset_to_defaults() {
        UserConfig fresh;
        fresh.bridge_token = bridge_token;
        fresh.beta.prompted = beta.prompted;
        fresh.beta.installed = beta.installed;
        fresh.beta.vote_consent = beta.vote_consent;
        fresh.beta.vote_id = beta.vote_id;
        fresh.beta.voted = beta.voted;
        fresh.autofill_profile = autofill_profile;  // the saved address is data, not a setting
        fresh.home_pins = home_pins;  // so are the own sites on the start page
        fresh.release_seen = release_seen;  // a reset does not announce the same release again
        fresh.history_keep = history_keep;  // the reset promises that the history stays
        // A reset is a choice made here: save() writes every key, except the kept ones, which stay as another window has them.
        for (const char* k : {"autofill_profile", "home_pins", "release_seen", "history_keep", "beta_reskins_prompted",
                              "beta_reskins_installed", "beta_vote_consent", "beta_vote_id", "beta_voted"})
            if (const auto it = synced_.find(k); it != synced_.end()) fresh.synced_.insert(*it);
        fresh.has_synced_ = has_synced_;
        *this = fresh;
    }

    // ---- Start page: removed top sites (hidden_top_sites) ----
    static constexpr size_t kMaxHiddenTopSites = 200;

    // "WWW.Example.com:8080" -> "example.com"; "" when it is not a plain host name.
    static std::string normalize_top_site_host(const std::string& raw) {
        size_t b = 0, e = raw.size();
        while (b < e && std::isspace(static_cast<unsigned char>(raw[b]))) ++b;
        while (e > b && std::isspace(static_cast<unsigned char>(raw[e - 1]))) --e;
        std::string h;
        for (size_t i = b; i < e; ++i) h.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i]))));
        const size_t colon = h.rfind(':');
        if (colon != std::string::npos) h.resize(colon);
        if (h.rfind("www.", 0) == 0) h.erase(0, 4);
        while (!h.empty() && h.back() == '.') h.pop_back();
        if (h.empty() || h.size() > 253 || h.find("..") != std::string::npos || h.front() == '.') return {};
        for (unsigned char c : h) if (!(std::isalnum(c) || c == '.' || c == '-')) return {};
        return h;
    }

    static std::vector<std::string> split_top_site_hosts(const std::string& lines) {
        std::vector<std::string> out;
        std::istringstream in(lines);
        std::string line;
        while (std::getline(in, line) && out.size() < kMaxHiddenTopSites) {
            const std::string h = normalize_top_site_host(line);
            if (!h.empty() && std::find(out.begin(), out.end(), h) == out.end()) out.push_back(h);
        }
        return out;
    }

    static std::string join_top_site_hosts(const std::vector<std::string>& hosts) {
        std::string out;
        for (const auto& h : hosts) out += (out.empty() ? "" : "\n") + h;
        return out;
    }

    // Clean list: valid hosts only, no duplicates, at most kMaxHiddenTopSites, one per line.
    static std::string sanitize_hidden_top_sites(const std::string& raw) {
        return join_top_site_hosts(split_top_site_hosts(raw));
    }

    // Accepts a host ("www.example.com") or an address ("https://example.com/a?b").
    bool is_top_site_hidden(const std::string& host_or_url) const {
        std::string h = host_or_url;
        const size_t scheme = h.find("://");
        if (scheme != std::string::npos) {
            h.erase(0, scheme + 3);
            const size_t cut = h.find_first_of("/?#");
            if (cut != std::string::npos) h.resize(cut);
            const size_t at = h.rfind('@');
            if (at != std::string::npos) h.erase(0, at + 1);
        }
        h = normalize_top_site_host(h);
        if (h.empty()) return false;
        const auto hosts = split_top_site_hosts(hidden_top_sites);
        return std::find(hosts.begin(), hosts.end(), h) != hosts.end();
    }

    // false when the host is not valid (nothing changes)
    bool hide_top_site(const std::string& host) {
        const std::string h = normalize_top_site_host(host);
        if (h.empty()) return false;
        auto hosts = split_top_site_hosts(hidden_top_sites);
        if (std::find(hosts.begin(), hosts.end(), h) == hosts.end()) {
            if (hosts.size() >= kMaxHiddenTopSites) hosts.erase(hosts.begin());
            hosts.push_back(h);
        }
        hidden_top_sites = join_top_site_hosts(hosts);
        return true;
    }

    // Undo of hide_top_site; false when the host was not hidden
    bool unhide_top_site(const std::string& host) {
        const std::string h = normalize_top_site_host(host);
        if (h.empty()) return false;
        auto hosts = split_top_site_hosts(hidden_top_sites);
        const auto it = std::find(hosts.begin(), hosts.end(), h);
        if (it == hosts.end()) return false;
        hosts.erase(it);
        hidden_top_sites = join_top_site_hosts(hosts);
        return true;
    }

    // ---- Start page: hidden cards (hidden_home_cards) ----
    // The cards of the start page, in the order they are listed in the config. Nothing else is accepted.
    // "import" (switching from another browser) and "setup" (the setup walkthrough) have no Settings switch; they are hidden
    // with their own x and come back with Settings -> Start page -> Show hidden cards.
    static const std::vector<std::string>& home_card_ids() {
        static const std::vector<std::string> ids = {"tools", "driftline", "progress", "extensions", "import", "setup"};
        return ids;
    }

    // "Driftline, bogus,progress,driftline" -> "driftline,progress": known ids only, lower case, no duplicates, canonical order.
    static std::string sanitize_hidden_home_cards(const std::string& raw) {
        std::vector<std::string> keep;
        std::string item;
        std::istringstream in(raw);
        while (std::getline(in, item, ',')) {
            std::string id;
            for (char c : item) if (!std::isspace(static_cast<unsigned char>(c))) id.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            if (std::find(home_card_ids().begin(), home_card_ids().end(), id) != home_card_ids().end() && std::find(keep.begin(), keep.end(), id) == keep.end()) keep.push_back(id);
        }
        std::string out;
        for (const auto& id : home_card_ids())
            if (std::find(keep.begin(), keep.end(), id) != keep.end()) out += (out.empty() ? "" : ",") + id;
        return out;
    }

    // The tools and Driftline cards already have a Settings switch (home_show_tools, home_show_driftline). "Hide this card"
    // on those two cards is that same switch, so Settings and the card always agree. The list holds only the cards
    // that have no switch (progress, extensions).
    bool* home_card_switch(const std::string& id) {
        return id == "tools" ? &home_show_tools : id == "driftline" ? &home_show_driftline : nullptr;
    }
    static std::string without_switch_cards(const std::string& list, bool* tools_listed = nullptr, bool* driftline_listed = nullptr) {
        std::string rest;
        std::istringstream in(sanitize_hidden_home_cards(list));
        std::string item;
        while (std::getline(in, item, ',')) {
            if (item == "tools") { if (tools_listed) *tools_listed = true; continue; }
            if (item == "driftline") { if (driftline_listed) *driftline_listed = true; continue; }
            rest += (rest.empty() ? "" : ",") + item;
        }
        return rest;
    }

    bool is_home_card_hidden(const std::string& id) const {
        if (id == "tools" && !home_show_tools) return true;
        if (id == "driftline" && !home_show_driftline) return true;
        const std::string list = "," + sanitize_hidden_home_cards(hidden_home_cards) + ",";
        return list.find("," + id + ",") != std::string::npos;
    }

    // false when the id is not a start page card (nothing changes)
    bool hide_home_card(const std::string& id) {
        if (std::find(home_card_ids().begin(), home_card_ids().end(), id) == home_card_ids().end()) return false;
        if (bool* sw = home_card_switch(id)) { *sw = false; return true; }
        hidden_home_cards = sanitize_hidden_home_cards(hidden_home_cards + "," + id);
        return true;
    }

    // false when the card was not hidden
    bool show_home_card(const std::string& id) {
        if (!is_home_card_hidden(id)) return false;
        if (bool* sw = home_card_switch(id)) *sw = true;  // the switch comes back on; fall through to drop a stale list entry
        std::string rest;
        std::istringstream in(sanitize_hidden_home_cards(hidden_home_cards));
        std::string item;
        while (std::getline(in, item, ',')) if (item != id) rest += (rest.empty() ? "" : ",") + item;
        hidden_home_cards = rest;
        return true;
    }

    // Settings -> Start page -> "Show hidden cards": the cards without a switch; false when none was hidden.
    // (Show tools / Show Driftline are their own switches.)
    bool show_all_home_cards() {
        const bool had = !without_switch_cards(hidden_home_cards).empty();
        hidden_home_cards.clear();
        return had;
    }

    // ---- config.ini keeps one line per key: newlines and backslashes of a text value are escaped ----
    static constexpr size_t kMaxSearchKeywordsText = 16384;
    static std::string escape_config_line(const std::string& s) {
        std::string out;
        for (char c : s) {
            if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else out.push_back(c);
        }
        return out;
    }
    static std::string unescape_config_line(const std::string& s) {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                const char n = s[++i];
                out.push_back(n == 'n' ? '\n' : n == 'r' ? '\r' : n);
            } else {
                out.push_back(s[i]);
            }
        }
        return out;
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
        return platform::user_data_dir(kDataDirName);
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
    // Why a custom search address is not accepted; "" when it is fine or empty. The settings page shows this text and its script
    // makes the same decisions (csProblem in builtin_pages.hpp), so keep the two in step.
    static std::string custom_search_problem(const std::string& u) {
        if (u.empty() || valid_custom_search_url(u)) return "";
        if (u.rfind("https://", 0) != 0) return "Must start with https://";
        const size_t at = u.find("%s");
        if (at == std::string::npos) return "Must contain %s";
        if (u.find("%s", at + 2) != std::string::npos) return "Use %s only once";
        const size_t host_end = u.find_first_of("/?#", 8);
        if (host_end == 8 || (host_end != std::string::npos && host_end > at) || at < 8 + 1) return "%s cannot be in the website name";
        if (u.size() > 300) return "Address is too long";
        return "Remove spaces and special characters";
    }
    // The address a search for "test" would open; "" when the template is not valid.
    static std::string custom_search_preview(const std::string& u, const std::string& query = "test") {
        if (!valid_custom_search_url(u)) return "";
        std::string out = u;
        out.replace(out.find("%s"), 2, query);
        return out;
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
        return "perow://home/";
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
        bool bm_mode_seen = false;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            chosen(k);  // an import is a choice made here (load() takes its snapshot afterwards)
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
            } else if (k == "ai_autoopen_shown") {
                ai_autoopen_shown = v.substr(0, 32);  // [fix3] 8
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
            } else if (k == "tab_links_open") {
                tab_links_open = tab_order::valid_links(v) ? v : "beside";
            } else if (k == "tab_after_close") {
                tab_after_close = tab_order::valid_after_close(v) ? v : "opener";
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
            } else if (k == "isolate_tabs") {
                isolate_tabs = (v == "1" || v == "true" || v == "on");
            } else if (k == "tor_whole_browser") {
                tor_whole_browser = (v == "1" || v == "true" || v == "on");
            } else if (k == "js_blocker_enabled") {
                js_blocker_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "permission_defaults") {
                permission_defaults = permission_defaults::sanitize(v);
            } else if (k == "confirm_close_tabs") {
                confirm_close_tabs = !(v == "0" || v == "false" || v == "off");
            } else if (k == "force_dark_web") {
                force_dark_web = (v == "1" || v == "true" || v == "on");
            } else if (k == "hidden_top_sites") {
                hidden_top_sites = sanitize_hidden_top_sites(unescape_config_line(v));
            } else if (k == "home_pins") {
                const std::string text = unescape_config_line(v);
                home_pins = text.size() <= 32768 ? text : "";  // each line is checked when it is read (start_tiles::parse)
            } else if (k == "home_sites") {
                home_sites = (v == "visited" || v == "own") ? v : "bookmarks";
            } else if (k == "home_sites_count") {
                home_sites_count = v == "4" ? 4 : v == "12" ? 12 : v == "16" ? 16 : 8;
            } else if (k == "show_tips") {
                show_tips = !(v == "0" || v == "false" || v == "off");
            } else if (k == "hidden_home_cards") {
                // an older list may still name the tools or Driftline card: that is the Settings switch now
                bool tools_listed = false, driftline_listed = false;
                hidden_home_cards = without_switch_cards(v, &tools_listed, &driftline_listed);
                if (tools_listed) home_show_tools = false;
                if (driftline_listed) home_show_driftline = false;
            } else if (k == "release_seen") {
                release_seen = valid_release_id(v) ? v : std::string();
            } else if (k == "search_keywords") {
                std::string text = unescape_config_line(v);
                search_keywords = text.size() > kMaxSearchKeywordsText ? std::string() : text;
            } else if (k == "ask_download_location") {
                ask_download_location = (v == "1" || v == "true" || v == "on");
            } else if (k == "remember_downloads") {
                remember_downloads = (v == "1" || v == "true" || v == "on");
            } else if (k == "history_keep") {
                history_keep = history_keep::valid(v) ? v : "session";
            } else if (k == "startup_url") {
                const std::string address = migrate_legacy_scheme(v);
                startup_url = valid_startup_url(address) ? address : "";
            } else if (k == "startup_pages") {
                const std::string text = unescape_config_line(v);
                startup_pages = text.size() <= 32768 ? text : "";  // each line is checked when it is read
            } else if (k == "spell_check") {
                spell_check = !(v == "0" || v == "false" || v == "off");
            } else if (k == "spell_check_languages") {
                spell_check_languages = sanitize_spell_languages(v);
            } else if (k == "adblock_enabled") {
                adblock_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "filter_list_path") {
                filter_list_path = valid_filter_list_path(v) ? v : "";
            } else if (k == "autofill_enabled") {
                autofill_enabled = (v == "1" || v == "true" || v == "on");
            } else if (k == "autofill_profile") {
                const std::string text = unescape_config_line(v);
                autofill_profile = valid_autofill_profile(text) ? text : "";
            } else if (k == "smooth_scrolling") {
                smooth_scrolling = !(v == "0" || v == "false" || v == "off");
            } else if (k == "reader_size") {
                reader_size = reader_look::step_from_text(v);
            } else if (k == "reader_width") {
                reader_width = reader_look::step_from_text(v);
            } else if (k == "reader_font") {
                reader_font = reader_look::valid_font(v) ? v : "serif";
            } else if (k == "reader_colors") {
                reader_colors = reader_look::valid_colors(v) ? v : "auto";
            } else if (k == "min_font_size") {
                try { min_font_size = clamp_min_font_size(std::stoll(v)); } catch (...) { min_font_size = 0; }
            } else if (k == "bookmarks_bar_mode") {
                if (valid_bookmarks_bar_mode(v)) { bookmarks_bar_mode = v; bm_mode_seen = true; }
            } else if (k == "unload_idle_tabs_minutes") {
                try {
                    const long long n = std::stoll(v);
                    unload_idle_tabs_minutes = valid_unload_idle_minutes(n) ? static_cast<int>(n) : 0;
                } catch (...) { unload_idle_tabs_minutes = 0; }
            } else if (k == "mouse_gestures") {
                mouse_gestures = (v == "1" || v == "true" || v == "on");
            } else if (k == "clear_cookies_on_exit") {
                clear_cookies_on_exit = (v == "1" || v == "true" || v == "on");
            } else if (k == "cookie_keep_sites") {
                cookie_keep_sites = sanitize_cookie_keep_sites(v);
            } else if (k == "email_links") {
                email_links = (v == "gmail" || v == "custom") ? v : "program";
            } else if (k == "email_links_url") {
                email_links_url = valid_custom_search_url(v) ? v : "";
            } else if (k == "ui_scale") {
                try { set_ui_scale(std::stod(v)); } catch (...) {}
            } else if (k == "tor_socks_port") {
                try {
                    int port = std::stoi(v);
                    if (port > 0 && port <= 65535) tor_socks_port = port;
                } catch (...) {}
            }
        }
        // Bookmarks bar: a file with a mode decides (the boolean follows it); an older file with only the boolean maps to always or never.
        if (bm_mode_seen) bookmarks_bar_enabled = (bookmarks_bar_mode == "always");
        else bookmarks_bar_mode = bookmarks_bar_enabled ? "always" : "never";
        // A replaced reskin still showing its own old colours moves to the new reskin's colours. Colours the
        // user picked separately stay.
        if (!beta.replaced_theme.empty() && theme_follows_reskin && theme == ThemeMode::CustomShared &&
            has_custom_theme && custom_theme_label == beta.replaced_theme) {
            import_shared_theme(beta::preset_theme_code(beta.preset), true);
        }
    }

    std::string export_config_text() const {
        return "# PEROW Config Export (by roman a. s. arco)\n" + settings_text();
    }

private:
    // Every key=value line of config.ini, from the values in memory.
    std::string settings_text() const {
        std::ostringstream out;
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
            << "ai_autoopen_shown=" << ai_autoopen_shown << "\n"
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
            << "tab_links_open=" << tab_links_open << "\n"
            << "tab_after_close=" << tab_after_close << "\n"
            << "update_manifest_url=" << update_manifest_url << "\n"
            << "homepage=" << homepage << "\n"
            << "extensions_store_url=" << extensions_store_url << "\n"
            << "forum_url=" << forum_url << "\n"
            << "ui_scale=" << ui_scale << "\n"
            << "tor_socks_port=" << tor_socks_port << "\n"
            << "isolate_tabs=" << (isolate_tabs ? "1" : "0") << "\n"
            << "tor_whole_browser=" << (tor_whole_browser ? "1" : "0") << "\n"
            << "js_blocker_enabled=" << (js_blocker_enabled ? "1" : "0") << "\n"
            << "permission_defaults=" << permission_defaults::sanitize(permission_defaults) << "\n"
            << "confirm_close_tabs=" << (confirm_close_tabs ? "1" : "0") << "\n"
            << "force_dark_web=" << (force_dark_web ? "1" : "0") << "\n"
            << "hidden_top_sites=" << escape_config_line(hidden_top_sites) << "\n"
            << "home_pins=" << escape_config_line(home_pins) << "\n"
            << "home_sites=" << home_sites << "\n"
            << "home_sites_count=" << home_sites_count << "\n"
            << "show_tips=" << (show_tips ? "1" : "0") << "\n"
            << "hidden_home_cards=" << sanitize_hidden_home_cards(hidden_home_cards) << "\n"
            << "release_seen=" << release_seen << "\n"
            << "search_keywords=" << escape_config_line(search_keywords) << "\n"
            << "ask_download_location=" << (ask_download_location ? "1" : "0") << "\n"
            << "remember_downloads=" << (remember_downloads ? "1" : "0") << "\n"
            << "history_keep=" << history_keep << "\n"
            << "startup_url=" << startup_url << "\n"
            << "startup_pages=" << escape_config_line(startup_pages) << "\n"
            << "spell_check=" << (spell_check ? "1" : "0") << "\n"
            << "spell_check_languages=" << spell_check_languages << "\n"
            << "adblock_enabled=" << (adblock_enabled ? "1" : "0") << "\n"
            << "filter_list_path=" << filter_list_path << "\n"
            << "autofill_enabled=" << (autofill_enabled ? "1" : "0") << "\n"
            << "autofill_profile=" << escape_config_line(autofill_profile) << "\n"
            << "smooth_scrolling=" << (smooth_scrolling ? "1" : "0") << "\n"
            << "reader_size=" << std::to_string(reader_size) << "\n"
            << "reader_width=" << std::to_string(reader_width) << "\n"
            << "reader_font=" << reader_font << "\n"
            << "reader_colors=" << reader_colors << "\n"
            << "min_font_size=" << min_font_size << "\n"
            << "bookmarks_bar_mode=" << bookmarks_bar_mode_effective() << "\n"
            << "unload_idle_tabs_minutes=" << unload_idle_tabs_minutes << "\n"
            << "mouse_gestures=" << (mouse_gestures ? "1" : "0") << "\n"
            << "clear_cookies_on_exit=" << (clear_cookies_on_exit ? "1" : "0") << "\n"
            << "cookie_keep_sites=" << cookie_keep_sites << "\n"
            << "email_links=" << email_links << "\n"
            << "email_links_url=" << email_links_url << "\n"
            << beta.export_text();
        return out.str();
    }

    // ---- several windows: what changed here, and what only in the file ----
    // Marks a key that has no line (custom_theme_code, the two vote keys). A real value never holds a line break.
    static constexpr const char* kAbsent = "\n";

    static std::map<std::string, std::string> setting_values(const std::string& text) {
        std::map<std::string, std::string> out;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            if (eq != std::string::npos) out[line.substr(0, eq)] = line.substr(eq + 1);
        }
        for (const char* k : {"custom_theme_code", "beta_vote_id", "beta_voted"}) out.emplace(k, kAbsent);
        return out;
    }

    // A list both windows changed: the file's entries, without the ones removed here, plus the ones added here.
    static std::string combine_lists(const std::string& was, const std::string& theirs, const std::string& mine, char sep) {
        const auto split = [sep](const std::string& s) {
            std::vector<std::string> out;
            std::istringstream in(s);
            std::string item;
            while (std::getline(in, item, sep)) if (!item.empty()) out.push_back(item);
            return out;
        };
        const auto has = [](const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); };
        const auto before = split(was), here = split(mine);
        std::vector<std::string> out;
        for (const auto& x : split(theirs))
            if (!(has(before, x) && !has(here, x)) && !has(out, x)) out.push_back(x);
        for (const auto& x : here)
            if (!has(before, x) && !has(out, x)) out.push_back(x);
        std::string joined;
        for (const auto& x : out) joined += (joined.empty() ? std::string() : std::string(1, sep)) + x;
        return joined;
    }

    // What save() writes when the file is there: own_text, except that a key not changed in this window has the file's value.
    std::string merged_settings_text(const std::string& own_text, const std::map<std::string, std::string>& file) const {
        const auto own = setting_values(own_text);
        const auto changed = [&](const std::string& key) {
            const auto was = synced_.find(key);
            return was == synced_.end() || own.at(key) != was->second;
        };
        const auto pick = [&](const std::string& key) -> std::string {
            const std::string& mine = own.at(key);
            const auto theirs = file.find(key);
            if (theirs == file.end()) return mine;
            // one setting in two keys: both from here or both from the file
            if (key == "bookmarks_bar_mode" || key == "bookmarks_bar_enabled")
                return changed("bookmarks_bar_mode") || changed("bookmarks_bar_enabled") ? mine : theirs->second;
            const auto was = synced_.find(key);
            if (was == synced_.end()) return mine;
            if (mine == was->second) return theirs->second;
            if (theirs->second == was->second) return mine;
            if (key == "home_pins" || key == "hidden_top_sites")
                return escape_config_line(combine_lists(unescape_config_line(was->second), unescape_config_line(theirs->second),
                                                        unescape_config_line(mine), '\n'));
            if (key == "cookie_keep_sites") return combine_lists(was->second, theirs->second, mine, ',');
            return mine;
        };
        std::string out;
        const auto add = [&](const std::string& key) {
            const std::string value = pick(key);
            if (value != kAbsent) out += key + "=" + value + "\n";
        };
        add("custom_theme_code");  // first: the theme line below may select it
        std::istringstream in(own_text);
        std::string line;
        while (std::getline(in, line)) {
            const std::string key = line.substr(0, line.find('='));
            if (key.size() < line.size() && key != "custom_theme_code") add(key);
        }
        for (const char* k : {"beta_vote_id", "beta_voted"})
            if (own.at(k) == kAbsent) add(k);
        return out;
    }

public:
    std::string export_config_to_file(const std::string& override_dir = "") const {
        std::error_code ec;
        std::filesystem::path dir = override_dir.empty()
            ? (std::filesystem::path(data_root_dir()) / "exports")
            : std::filesystem::path(override_dir);
        std::filesystem::create_directories(dir, ec);
        std::filesystem::path out_path = dir / ("perow-config-" + std::to_string(static_cast<long long>(std::time(nullptr))) + ".ini");
        std::ofstream out(out_path, std::ios::trunc);
        out << export_config_text();
        return out_path.string();
    }

    // ==================== LOAD AND SAVE ====================
    void load(const std::string& override_path = "") {
        std::string p = override_path.empty() ? config_path() : override_path;
        std::ifstream in(p);
        std::error_code ec;
        const bool missing = !std::filesystem::exists(p, ec);
        if (missing) release_seen = kBetaRelease;  // a new profile: nothing is news
        if (in) {
            std::ostringstream ss;
            ss << in.rdbuf();
            import_config_text(ss.str());
        } else if (!missing) {
            return;
        }
        synced_ = setting_values(settings_text());
        has_synced_ = true;
    }

    // Every window is a process and writes the whole file, so a key this window did not change keeps what the file says.
    // The members stay as they are: live settings do not jump.
    void save(const std::string& override_path = "") const {
        std::string p = override_path.empty() ? config_path() : override_path;
        std::error_code ec;
        const std::filesystem::path folder = std::filesystem::path(p).parent_path();
        std::filesystem::create_directories(folder, ec);
        const std::string own = settings_text();
        const platform::FolderLock lock(folder.empty() ? std::filesystem::path(".") : folder);  // between the read and the write
        std::string text = own;
        if (has_synced_) {
            std::ifstream in(p);
            std::ostringstream ss;
            // missing, unreadable or empty is not "all defaults": then everything comes from here
            if (in && ss << in.rdbuf()) {
                UserConfig on_disk;
                on_disk.import_config_text(ss.str());  // old spellings are normalised
                // a folder that is gone for now (drive not mounted) is not a changed setting
                if (on_disk.download_dir.empty()) {
                    const auto raw = setting_values(ss.str());
                    if (const auto it = raw.find("download_dir"); it != raw.end()) on_disk.download_dir = it->second;
                }
                text = merged_settings_text(own, setting_values(on_disk.settings_text()));
            }
        }
        // The file holds a postal address, search keywords and start-up address: write it privately.
        if (!platform::write_private_file(p, text)) return;  // the change goes out with the next save
        synced_ = setting_values(own);  // own values, never the merged ones: this window still shows its old ones
        has_synced_ = true;
    }

    // ---- what counts as changed here ----
    // Chosen in this window although the value may look unchanged (a switch showing an old state): save() writes it.
    void chosen(const std::string& key) { synced_.erase(key); }
    // The value was just taken over from the shared file: it is not a change made here.
    void adopt(const std::string& key) {
        if (!has_synced_) return;
        const auto own = setting_values(settings_text());
        if (const auto it = own.find(key); it != own.end()) synced_[key] = it->second;
    }
    // "Keep history" as last read or written; "" after chosen().
    std::string synced_history_keep() const {
        if (!has_synced_) return "session";
        const auto it = synced_.find("history_keep");
        return it == synced_.end() ? std::string() : it->second;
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
// True when `dir` holds only what an install puts there (helpers that `make install` copies, the installer's first
// choices): not a profile yet, so older data still moves in beside those files.
inline bool holds_only_install_files(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    static const char* const kInstalled[] = {"goruntime.wasm", "horeyeus-udp", "chatd", "app.wasm", "icons",
                                             "language.seed", "reskins.seed"};
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (std::find(std::begin(kInstalled), std::end(kInstalled), name) == std::end(kInstalled)) return false;
    }
    return !ec;
}

// One-time copy of an older data directory into the current one, so users of earlier builds keep bookmarks, settings,
// notes, saved sites, extensions and their account. Only runs when the current directory holds no profile yet. The
// older directory is left intact. The old auto-updater payload (app/, staging, backup, downloads, installed version)
// is skipped so the new launcher fetches a fresh build. Returns true when a migration happened.
inline bool migrate_legacy_data_dir(const std::string& new_dir, const std::string& old_dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (new_dir.empty() || old_dir.empty() || fs::path(new_dir) == fs::path(old_dir)) return false;
    if (!fs::is_directory(old_dir, ec)) return false;
    const bool install_files = holds_only_install_files(new_dir);
    if (fs::exists(new_dir, ec) && !install_files) return false;

    static const char* const kSkip[] = {"app", "app.staging", "app.backup", "updates", "installed_version.ini"};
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
    if (ok && install_files) {  // what the install put there stays, over the older copies
        std::error_code cec;
        fs::copy(new_dir, staging, fs::copy_options::recursive | fs::copy_options::copy_symlinks | fs::copy_options::overwrite_existing, cec);
        if (!cec) fs::remove_all(new_dir, cec);
        if (cec) ok = false;
    }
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

// Only the newest older folder that holds a profile is carried over: an older one must never take the place of a newer
// one, so a copy that failed is left for the next start. A folder with only install files does not hide an older profile.
inline bool migrate_data_dir_chain(const std::string& new_dir, const std::vector<std::string>& old_dirs) {
    std::error_code ec;
    std::string pick;
    for (const auto& old_dir : old_dirs) {
        if (!std::filesystem::is_directory(old_dir, ec)) continue;
        if (!holds_only_install_files(old_dir)) { pick = old_dir; break; }
        if (pick.empty()) pick = old_dir;  // carried only when no older folder holds a profile
    }
    return !pick.empty() && migrate_legacy_data_dir(new_dir, pick);
}

// Run at start by the browser and the launcher, before anything reads the profile.
inline bool migrate_legacy_data_dir() {
    std::vector<std::string> old_dirs;
    for (const char* name : kLegacyDataDirNames) old_dirs.push_back(platform::user_data_dir(name));
    return migrate_data_dir_chain(UserConfig::data_root_dir(), old_dirs);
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
