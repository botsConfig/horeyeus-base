// browser_ui.cpp: Linux port of the browser window (GTK3 + WebKitGTK through the hand-written ABI in gtk_webkit_abi.hpp).
// Holds tabs, toolbar, menus, tab drag, privacy panel, the page message bridge and the perow:// built-in pages.
#include <csignal>
#include "go_native_linux.hpp"
#include "command_palette.hpp"
#include "history_suggest.hpp"
#include "web_suggest.hpp"
#include "navigation.hpp"
#include "content_scripts.hpp"
#include "password_gen.hpp"
#include "sessions_store.hpp"
#include "ui_life.hpp"
#include "ui_gaps.hpp"  // [gaps] pure helpers of the gaps wiring (A77, B51, ...)
#include "search_keywords.hpp"
#include "closed_tabs_store.hpp"
#include "find_options.hpp"
#include "find_seed.hpp"
#include "ui_keys.hpp"
#include "ui_sugg.hpp"
#include "site_prefs.hpp"
#include "permission_defaults.hpp"
#include "startup_pages.hpp"
#include "tools_pages.hpp"
#include "page_facts.hpp"  // Page info: certificate parts and the words about a page
#include "about_page.hpp"
#include "tabs_page.hpp"
#include "ui_data.hpp"  // [data] pure helpers of the data-page wiring
#include "browser_ui.hpp"
#include "bookmarks_bulk.hpp"
#include "gtk_bookmark_pop.hpp"
#include "gtk_kept_cookies.hpp"

#include "builtin_pages.hpp"
#include "js_payloads.hpp"
#include "passkeys_gtk.hpp"
#include "passkeys_openssl.hpp"
#include "vault.hpp"
#include "ai_service.hpp"
#include "ai_bridge.hpp"
#include "ai_panel.hpp"
#include "ai_secrets.hpp"
#include "debug_log.hpp"
#include "download_log.hpp"
#include "passkeys_libsecret.hpp"
#include "platform.hpp"
#include "reskin_runtime.hpp"
#include "ui_i18n.hpp"
#include "gtk_icons.hpp"
#include "close_guard.hpp"
#include "gtk_close_ask.hpp"
#include "corner_style.hpp"
#include "tab_colors.hpp"
#include "window_state.hpp"
#include "chrome_layout.hpp"
#include "page_finish.hpp"
#include "page_actions.hpp"
#include "page_messages.hpp"
#include "filter_list.hpp"
#include "favicon_cache.hpp"
#include "favicon_fetch.hpp"
#include "port_common.hpp"
#include "reader_look.hpp"
#include "external_links.hpp"
#include "ui_save.hpp"
#include "copy_address.hpp"
#include "open_file.hpp"
#include "ui_fix.hpp"  // [fix]
#include "ui_fix3.hpp"  // [fix3]
#include "ui_fix4.hpp"  // [fix4]
#include "tab_drag.hpp"
#include "ui_tabs.hpp"
#include "community_api.hpp"
#include "community_pages.hpp"
#include <tuple>
#include "updater.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <thread>
#include <unordered_set>
#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace horeyeus {

// ==================== FILE-LOCAL HELPERS ====================
namespace {

bool is_web_uri(const std::string& uri) {
    return uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0;
}

// ==================== THEME CSS BUILDERS ====================
// Reskin / developer beta layouts: tab look, placement-aware tab-bar chrome and density. Only emitted
// for an active installed reskin (or HOREYEUS_DEV=1) and only for non-classic values, so the
// Original look's CSS stays byte-identical.
template <typename Px>
std::string build_beta_css(const UserConfig& cfg, const ThemePalette& pal, const tabcolors::TabColors& tc, Px px) {
    const std::string style = cfg.beta.get(beta::kTabStyle);
    const std::string pos = cfg.beta.get(beta::kTabPosition);
    const std::string density = cfg.beta.get(beta::kDensity);
    const std::string& bar = pal.bar;
    const std::string& panel = pal.panel;
    const std::string& fg = pal.fg;
    const std::string& border = pal.border;
    const std::string& accent = pal.accent;
    const std::string& accent_fg = pal.accent_fg;
    const std::string& info = pal.info;
    const std::string& ok = pal.ok;
    const std::string& tor = pal.tor;
    // Every state selector the classic rules use, so a style fully replaces the classic borders.
    const std::string all_states =
        ".tab-item, .tab-item.tab-active, .tab-item.tab-split, .tab-item.tab-iso, .tab-item.tab-tor";
    std::ostringstream c;

    // The default tab look (pill row, accent indicator, status dot) must not leak into a saved tab style:
    // reset to the classic base the style rules below were written against.
    if (!style.empty() && style != "classic") {
        c << all_states << " { border: 1px solid transparent; border-bottom: none; margin: 0px 2px 0px 0px; box-shadow: none; min-height: 0px;"
          << " border-radius: " << px(8) << "px " << px(8) << "px 0px 0px; }\n"
          << ".tab-item .tab-dot, .tab-item.tab-iso .tab-dot, .tab-item.tab-tor .tab-dot, .tab-item.tab-split .tab-dot"
          << " { min-width: 0px; margin: 0px; background-color: transparent; }\n";
    }
    if (style == "folder") {
        const bool flip = (pos == "bottom");
        const std::string radius = flip ? ("0px 0px " + std::to_string(px(10)) + "px " + std::to_string(px(10)) + "px")
                                        : (std::to_string(px(10)) + "px " + std::to_string(px(10)) + "px 0px 0px");
        const char* open_side = flip ? "border-top" : "border-bottom";
        const char* edge_side = flip ? "border-bottom" : "border-top";
        const bool closed = (pos == "left" || pos == "inline");  // no toolbar edge to merge into: outline all sides
        c << all_states << " { border-radius: " << (closed ? std::to_string(px(8)) + "px" : radius) << "; background-color: " << tc.fill
          << "; border: 1px solid " << tc.line << "; margin-right: " << px(2) << "px; }\n";
        if (!closed) c << all_states << " { " << open_side << ": none; }\n";
        c << ".tab-item.tab-active { background-color: " << (closed ? tc.active : bar) << "; border-color: " << accent << "; "
          << edge_side << ": 2px solid " << accent << "; }\n"
          << ".tab-item.tab-iso { " << edge_side << ": 2px solid " << info << "; }\n"
          << ".tab-item.tab-tor { " << edge_side << ": 2px solid " << tor << "; }\n"
          << ".tab-item.tab-split { " << edge_side << ": 2px solid " << ok << "; }\n";
        if (pos == "top") c << "#tab-bar { border-bottom: none; padding-top: " << px(5) << "px; }\n";
    } else if (style == "underline") {
        c << all_states << " { background-color: " << tc.fill << "; border: none; border-bottom: 2px solid " << tc.line << "; margin-right: "
          << px(6) << "px; }\n"
          << ".tab-item.tab-iso { border-bottom-color: " << info << "; box-shadow: inset 0px -2px 0px 0px " << info << "; }\n"
          << ".tab-item.tab-tor { border-bottom-color: " << tor << "; box-shadow: inset 0px -2px 0px 0px " << tor << "; }\n"
          << ".tab-item.tab-split { border-bottom-color: " << ok << "; box-shadow: inset 0px -2px 0px 0px " << ok << "; }\n"
          << ".tab-item.tab-active { background-color: " << tc.active << "; border-bottom: 2px solid " << accent << "; }\n"
          << ".tab-item.tab-active .tab-btn { color: " << fg << "; }\n";
    } else if (style == "pill") {
        c << all_states << " { border-radius: 999px; background-color: " << tc.fill << "; border: 1px solid " << tc.line
          << "; margin: " << px(3) << "px " << px(4) << "px " << px(3) << "px 0px; padding: 0px " << px(4) << "px; }\n"
          << ".tab-item.tab-iso { border-color: " << info << "; box-shadow: inset 0px 0px 0px 1px " << info << "; }\n"
          << ".tab-item.tab-tor { border-color: " << tor << "; box-shadow: inset 0px 0px 0px 1px " << tor << "; }\n"
          << ".tab-item.tab-split { border-color: " << ok << "; box-shadow: inset 0px 0px 0px 1px " << ok << "; }\n"
          << ".tab-item.tab-active { background-color: " << accent << "; border-color: " << accent << "; }\n"
          << ".tab-item.tab-active .tab-btn, .tab-item.tab-active .tab-close, .tab-item.tab-active .tab-mute { color: " << accent_fg << "; }\n"
          << ".tab-close, .tab-mute { border-radius: 999px; }\n";
    } else if (style == "bracket") {
        c << all_states << " { border-radius: 0px; background-color: " << tc.fill << "; border: 1px solid " << tc.line << "; margin-right: "
          << px(4) << "px; }\n"
          << ".tab-btn, .tab-btn label { font-family: 'JetBrains Mono', 'DejaVu Sans Mono', monospace; font-size: " << px(11)
          << "px; letter-spacing: 1px; }\n"
          << ".tab-item.tab-iso { border-bottom: 1px solid " << info << "; box-shadow: inset 0px -2px 0px 0px " << info << "; }\n"
          << ".tab-item.tab-tor { border-bottom: 1px solid " << tor << "; box-shadow: inset 0px -2px 0px 0px " << tor << "; }\n"
          << ".tab-item.tab-split { border-bottom: 1px solid " << ok << "; box-shadow: inset 0px -2px 0px 0px " << ok << "; }\n"
          << ".tab-item.tab-active { background-color: " << tc.active << "; border-left: 1px solid " << accent
          << "; border-right: 1px solid " << accent << "; border-top: 1px solid " << accent << "; }\n"
          << ".tab-item.tab-active .tab-btn { color: " << tc.accent_text << "; }\n";
    } else if (style == "indicator") {
        c << all_states << " { border-radius: 0px; background-color: " << tc.fill << "; border: 1px solid " << tc.line << "; border-left: 3px solid "
          << tc.line << "; margin: 0px " << px(2) << "px " << px(1) << "px 0px; }\n"
          << ".tab-item.tab-iso { border-left-color: " << info << "; box-shadow: inset 2px 0px 0px 0px " << info << "; }\n"
          << ".tab-item.tab-tor { border-left-color: " << tor << "; box-shadow: inset 2px 0px 0px 0px " << tor << "; }\n"
          << ".tab-item.tab-split { border-left-color: " << ok << "; box-shadow: inset 2px 0px 0px 0px " << ok << "; }\n"
          << ".tab-item.tab-active { background-color: " << tc.active << "; border-color: " << accent << "; }\n"
          << ".tab-item.tab-active .tab-btn { color: " << fg << "; }\n";
    }

    // Placement-aware tab-bar chrome.
    if (pos == "bottom") {
        c << "#tab-bar.tabs-bottom { border-bottom: none; border-top: 1px solid " << border << "; padding: 0px " << px(4) << "px "
          << px(2) << "px " << px(4) << "px; }\n";
        if (style == "classic") {
            c << "#tab-bar.tabs-bottom .tab-item.tab-active { box-shadow: inset 0px 2px 0px 0px " << accent << "; }\n";
        }
    } else if (pos == "left") {
        c << "#tab-bar.tabs-left { background-color: " << panel << "; border-bottom: none; border-right: 1px solid " << border
          << "; padding: " << px(6) << "px " << px(4) << "px; }\n"
          << "#tab-bar.tabs-left .tab-btn { padding-top: " << px(6) << "px; padding-bottom: " << px(6) << "px; }\n";
        // Pill brings its own vertical margins; every other look needs a gap between stacked tabs.
        if (style != "pill") c << "#tab-bar.tabs-left .tab-item { margin: 0px 0px " << px(2) << "px 0px; }\n";
        if (style == "classic")
            c << "#tab-bar.tabs-left .tab-item.tab-active { box-shadow: inset 2px 0px 0px 0px " << accent << "; }\n";
    } else if (pos == "inline") {
        c << "#tab-bar.tabs-inline { background-color: transparent; border: none; padding: 0px; }\n"
          << "#tab-bar.tabs-inline .tab-btn { padding-top: " << px(3) << "px; padding-bottom: " << px(3) << "px; }\n";
    }

    if (density == "compact") {
        c << "#tab-bar { padding-top: " << px(1) << "px; }\n"
          << ".tab-btn { padding: " << px(3) << "px " << px(6) << "px; min-height: " << px(17) << "px; }\n"
          << ".tab-close { padding: " << px(1) << "px " << px(4) << "px; min-width: " << px(14) << "px; min-height: " << px(14) << "px; }\n"
          << ".tab-mute { padding: " << px(1) << "px " << px(2) << "px; min-width: " << px(14) << "px; min-height: " << px(14) << "px; }\n"
          << "#home-bar { padding: " << px(3) << "px " << px(4) << "px; }\n"
          << ".plain-btn, .icon-btn, #downloads-btn, #share-btn, #menu-btn { padding: " << px(3) << "px " << px(6) << "px; min-height: " << px(18)
          << "px; }\n"
          << "#privacy-btn, #sec-badge { padding: " << px(2) << "px " << px(5) << "px; }\n"
          << "#url-entry { padding: " << px(3) << "px " << px(7) << "px; min-height: " << px(18) << "px; }\n";
    } else if (density == "comfortable") {
        c << ".tab-btn { padding: " << px(7) << "px " << px(11) << "px; min-height: " << px(31) << "px; }\n"
          << ".tab-close { padding: " << px(3) << "px " << px(8) << "px; min-width: " << px(26) << "px; min-height: " << px(26) << "px; }\n"
          << ".tab-mute { padding: " << px(3) << "px " << px(4) << "px; min-width: " << px(26) << "px; min-height: " << px(26) << "px; }\n"
          << "#home-bar { padding: " << px(7) << "px " << px(8) << "px; }\n"
          << ".plain-btn, .icon-btn, #downloads-btn, #share-btn, #menu-btn { padding: " << px(6) << "px " << px(11) << "px; min-height: "
          << px(34) << "px; min-width: " << px(34) << "px; }\n"
          << "#privacy-btn, #sec-badge { padding: " << px(5) << "px " << px(9) << "px; }\n"
          << "#url-entry { padding: " << px(6) << "px " << px(13) << "px; min-height: " << px(34) << "px; }\n";
    }
    return c.str();
}

// Reduced motion: GTK's own animation switch (gtk-enable-animations, which follows the desktop's "reduce
// motion" setting), or HOREYEUS_REDUCE_MOTION=1. When off, the theme emits `transition: none` everywhere.
bool animations_enabled() {
    if (const char* e = std::getenv("HOREYEUS_REDUCE_MOTION")) {
        if (e[0] == '1') return false;
    }
    gboolean on = 1;
    if (GtkSettings* s = gtk_settings_get_default()) g_object_get(s, "gtk-enable-animations", &on, nullptr);
    return on != 0;
}

std::string build_theme_css(const UserConfig& cfg) {
    const ThemePalette pal = cfg.palette();
    const double sc = std::clamp(cfg.ui_scale, 0.75, 2.0);
    auto px = [sc](int base) { return std::max(1, static_cast<int>(std::round(base * sc))); };

    const std::string& bg = pal.bg;
    const std::string& bar = pal.bar;
    const std::string& panel = pal.panel;
    const std::string& card = pal.card;
    const std::string& fg = pal.fg;
    const std::string& muted = pal.muted;
    const std::string& border = pal.border;
    const std::string& strong = pal.strong;
    const std::string& accent = pal.accent;
    const std::string& accent_fg = pal.accent_fg;
    const std::string& ok = pal.ok;
    const std::string& info = pal.info;
    const std::string& danger = pal.danger;
    const std::string& tor = pal.tor;
    const std::string& on_ok = pal.on_ok;
    const std::string& on_danger = pal.on_danger;
    const std::string on_info = is_hex_light(info) ? "#0E0E14" : "#FFFFFF";
    const std::string on_tor = is_hex_light(tor) ? "#0E0E14" : "#FFFFFF";
    const bool layout_on = beta::dev_enabled() || cfg.beta.active();
    // The left placement paints the strip in the panel colour; inline tabs sit on the toolbar (bar colour).
    const std::string& tab_strip = (layout_on && cfg.beta.get(beta::kTabPosition) == "left") ? panel : bar;
    const tabcolors::TabColors tc = tabcolors::tab_colors(pal, tab_strip);

    std::ostringstream css;
    css << "* { font-family: 'Inter', 'Cantarell', 'Noto Sans', 'DejaVu Sans', sans-serif; font-size: " << px(13)
        << "px; border-radius: 0px; box-shadow: none; text-shadow: none; transition: none; }\n"
        // Modern base: soft corners on controls (corner styles override below), no shadows/blur/animations.
        << "button, entry, .panel-summary, .switch-card, scrollbar slider { border-radius: " << px(8) << "px; }\n"
        << "popover, popover.menu-popover { border-radius: " << px(12) << "px; }\n"
        << "window, #horeyeus-window { background-color: " << bg << "; color: " << fg << "; }\n"
        << "#horeyeus-window.horeyeus-fullscreen { background-color: #000000; }\n"
        << "#tab-bar { background-color: " << bar << "; border-bottom: 1px solid " << border << "; padding: " << px(4) << "px " << px(8) << "px; }\n"
        // Default tab look: inactive tabs get a fill and a 3:1 outline (tab_colors.hpp); the active tab gets an
        // accent outline and a 2px accent indicator.
        << ".tab-item { background-color: " << tc.fill << "; background-image: none; border: 1px solid " << tc.line << "; border-radius: " << px(8)
        << "px; margin: 0px " << px(2) << "px 0px 0px; min-height: " << px(36) << "px; }\n"
        << ".tab-item:hover { background-color: " << tc.hover << "; }\n"
        << ".tab-item.tab-asleep .tab-btn { opacity: 0.6; }\n"  // [gaps] A77: an unloaded tab's label is dimmed (opacity only, no new colour)
        << ".tab-item.tab-grouped { border-top-color: " << accent << "; }\n"  // [tabs] A55: tab group marker, existing accent
        << ".tab-item.tab-active { background-color: " << tc.active << "; border-color: " << accent << "; box-shadow: inset 0px -2px 0px 0px " << accent << "; }\n"
        // Status dot instead of a coloured border: isolated (info), Tor, split screen (ok).
        << ".tab-dot { min-width: " << px(6) << "px; min-height: " << px(6) << "px; border-radius: 999px; margin: 0px 0px 0px " << px(10)
        << "px; padding: 0px; background-color: transparent; }\n"
        << ".tab-item.tab-iso .tab-dot { background-color: " << tc.dot_iso << "; }\n"
        << ".tab-item.tab-tor .tab-dot { background-color: " << tc.dot_tor << "; }\n"
        << ".tab-item.tab-split .tab-dot { background-color: " << tc.dot_split << "; }\n"
        // Tab drag: the real tab follows the pointer, lifted: card colour, accent outline, slightly see-through.
        << ".tab-item.tab-dragging { opacity: 0.85; background-color: " << tc.active << "; border-color: " << accent << "; }\n"
        << "#tab-ghost { background-color: " << card << "; color: " << fg << "; border: 1px solid " << accent << "; border-radius: " << px(8)
        << "px; padding: 0px " << px(14) << "px; font-weight: 600; }\n"
        << "#split-bar { background-color: " << bar << "; border-bottom: 1px solid " << ok << "; border-left: 2px solid " << accent << "; padding: 3px 6px; }\n"
        << "#split-title { color: " << ok << "; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << "#split-container { border-left: 2px solid " << accent << "; background-color: " << bg << "; }\n"
        << "#ext-dialog { background-color: " << panel << "; color: " << fg << "; padding: 14px; border: 1px solid " << border << "; }\n"
        << ".tab-btn { background-color: transparent; background-image: none; color: " << tc.text << "; border: none; padding: 0px " << px(8)
        << "px; min-height: " << px(34) << "px; font-weight: 500; }\n"
        << ".tab-item:hover .tab-btn { color: " << fg << "; }\n"
        << ".tab-item.tab-active .tab-btn { color: " << fg << "; font-weight: 600; }\n"
        << ".tab-btn:hover { color: " << fg << "; }\n"
        // Close button: always laid out (44px wide target), visible on hover and on the active tab.
        << ".tab-close { background-color: transparent; background-image: none; color: " << tc.text << "; border: none; border-radius: " << px(8)
        << "px; padding: 0px; min-width: " << px(44) << "px; min-height: " << px(34) << "px; opacity: 0; }\n"
        << ".tab-item:hover .tab-close, .tab-item.tab-active .tab-close { opacity: 1; }\n"
        // Set by fit_tabs_to_window(): close button on every tab, and less padding on very small tabs.
        << "#tab-bar.tabs-close-always .tab-close { opacity: 1; }\n"
        << "#tab-bar.tabs-tight .tab-item .tab-btn { padding-left: " << px(2) << "px; padding-right: " << px(2) << "px; min-width: 0px; }\n"
        << "#tab-bar.tabs-tight .tab-item .tab-mute { min-width: " << px(20) << "px; padding: 0px; }\n"
        << "#tab-bar.tabs-tight .tab-item .tab-dot { margin: 0px 0px 0px " << px(2) << "px; }\n"
        << ".tab-close:hover { background-color: " << tc.line << "; color: " << fg << "; }\n"
        // Mute button: only present while the tab plays audio or is muted, and then always visible.
        << ".tab-mute { background-color: transparent; background-image: none; color: " << tc.text << "; border: none; border-radius: " << px(8)
        << "px; padding: 0px; min-width: " << px(24) << "px; min-height: " << px(34) << "px; }\n"
        << ".tab-item.tab-active .tab-mute { color: " << fg << "; }\n"
        << ".tab-mute:hover { background-color: " << tc.line << "; color: " << fg << "; }\n"
        // Pinned tab: icon only in a horizontal strip (fit_tabs_to_window gives it a fixed width), so the title padding goes.
        // In the side strip the title stays and a small pin marker takes the close button's place.
        << ".tab-item.tab-pinned .tab-btn { padding-left: " << px(2) << "px; padding-right: " << px(2) << "px; min-width: 0px; }\n"
        << ".tab-item.tab-pinned .tab-dot { margin: 0px 0px 0px " << px(2) << "px; }\n"
        << ".tab-pin { color: " << accent << "; background-color: transparent; background-image: none; border: none; padding: 0px " << px(4)
        << "px; min-height: " << px(34) << "px; }\n"
        << "#home-bar { background-color: " << bar << "; border-bottom: 1px solid " << border << "; padding: " << px(4) << "px " << px(8) << "px; }\n"
        // Bookmarks bar: a thin row under the toolbar, same background and bottom border as the toolbar.
        << "#bookmarks-bar { background-color: " << bar << "; border-bottom: 1px solid " << border << "; padding: " << px(2) << "px " << px(8)
        << "px; min-height: " << px(30) << "px; }\n"
        << ".bm-item, .bm-more { background-color: transparent; background-image: none; color: " << fg << "; border: 1px solid transparent; border-radius: " << px(6)
        << "px; padding: 0px " << px(8) << "px; min-height: " << px(26) << "px; min-width: 0px; }\n"
        << ".bm-item:hover, .bm-more:hover { background-color: " << card << "; }\n"
        << ".bm-item label, .bm-more label { font-size: " << px(12) << "px; font-weight: 500; }\n"
        << ".bm-empty { color: " << muted << "; font-size: " << px(12) << "px; }\n"
        << ".plain-btn { background-color: transparent; background-image: none; color: " << fg << "; border: 1px solid transparent; padding: " << px(4) << "px " << px(9) << "px; min-height: " << px(28) << "px; min-width: " << px(28) << "px; font-weight: 500; font-size: " << px(13) << "px; }\n"
        << ".plain-btn:hover { background-color: " << card << "; color: " << fg << "; border-color: " << border << "; }\n"
        << ".plain-btn:disabled { color: " << border << "; border-color: transparent; background-color: transparent; }\n"
        // Toolbar / tab-bar icon buttons: one neutral colour, transparent until hovered, 36px buttons, 8px radius.
        << ".icon-btn { background-color: transparent; background-image: none; color: " << fg << "; border: 1px solid transparent; border-radius: " << px(8)
        << "px; padding: 0px; min-width: " << px(36) << "px; min-height: " << px(36) << "px; font-size: " << px(18) << "px; font-weight: 500; }\n"
        << ".icon-btn:hover { background-color: " << card << "; }\n"
        << ".icon-btn:active { background-color: " << border << "; }\n"
        << ".icon-btn.panel-active, .icon-btn.dl-active { background-color: " << card << "; color: " << accent << "; }\n"
        << "button.icon-btn:focus { outline: 1px solid " << accent << "; outline-offset: -3px; }\n"
        << ".icon-btn:disabled { color: " << border << "; background-color: transparent; }\n"
        << "#tab-bar .icon-btn { min-height: " << px(36) << "px; }\n"
        << "#new-tab-btn { min-width: " << px(36) << "px; min-height: " << px(36) << "px; padding: 0px; margin: 0px; }\n"
        << ".icon { min-width: " << px(20) << "px; min-height: " << px(20) << "px; }\n"
        << ".icon-sm { min-width: " << px(18) << "px; min-height: " << px(18) << "px; }\n"
        << ".tab-btn .tab-icon { min-width: " << px(16) << "px; min-height: " << px(16) << "px; }\n"
        // Small count pill (privacy shield, downloads).
        << ".badge { background-color: " << border << "; color: " << fg << "; border-radius: 999px; font-size: " << px(12) << "px; font-weight: 600; padding: 0px "
        << px(6) << "px; min-height: " << px(16) << "px; min-width: " << px(16) << "px; margin: 0px 0px 0px " << px(2) << "px; }\n"
        << ".bm-on { color: " << fg << "; }\n"
        << ".bm-active { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        // Generic popover (touch text bubble, emoji picker): first, so the menu-popover rule below keeps its own look.
        << "popover { background-color: " << panel << "; color: " << fg << "; border: 1px solid " << border << "; }\n"
        << "popover.menu-popover { background-color: " << panel << "; color: " << fg << "; border: 1px solid " << border << "; padding: " << px(8) << "px; }\n"
        << "popover.menu-popover combobox button { background-color: " << bg << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: 0px " << px(12) << "px; min-height: " << px(34) << "px; }\n"
        // Where the keyboard is (Tab in the bookmark window): the inner ring of the text fields, which follows the corners.
        << "popover.menu-popover combobox button:focus, popover.menu-popover .plain-btn:focus { outline-style: none; box-shadow: inset 0px 0px 0px 1px " << accent << "; }\n"
        << "popover.menu-popover .plain-btn.bm-active:focus { box-shadow: inset 0px 0px 0px 2px " << accent << ", inset 0px 0px 0px 4px " << bg << "; }\n"
        // The AI drop-down: the web view fills the popover, a thin frame keeps its square corners inside the rounded border.
        << "popover.ai-popover { padding: " << px(5) << "px; }\n"
        // Three-dots menu: one scrollable list of grouped rows (icon, label, shortcut or switch).
        << ".menu-group-lbl { color: " << muted << "; font-size: " << px(12) << "px; font-weight: 600; padding: " << px(10) << "px " << px(10) << "px " << px(4) << "px " << px(10) << "px; }\n"
        << ".menu-row { background-color: transparent; background-image: none; color: " << fg << "; border: 1px solid transparent; border-radius: " << px(8)
        << "px; padding: 0px " << px(10) << "px; min-height: " << px(36) << "px; }\n"
        << ".menu-row:hover { background-color: " << card << "; }\n"
        << ".menu-row label { font-size: " << px(13) << "px; font-weight: 400; }\n"
        << ".menu-row .icon { color: " << muted << "; }\n"
        << ".menu-key { color: " << muted << "; font-size: " << px(12) << "px; }\n"
        // Address-bar suggestions: the menu popover look, a tighter frame, selected row in card colour with an accent icon.
        << "popover.suggest-popover { padding: " << px(4) << "px; margin: 0px; }\n"
        << ".suggest-row .icon-sm { color: " << muted << "; }\n"
        << ".suggest-row.suggest-sel { background-color: " << card << "; }\n"
        << ".suggest-row.suggest-sel .icon-sm { color: " << accent << "; }\n"
        // Quick find palette (Ctrl+K): the same popover and rows, plus its own entry and the hint line under it.
        << "popover.palette-popover { padding: " << px(10) << "px; }\n"
        << ".palette-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; caret-color: " << accent
        << "; border: 1px solid " << border << "; border-radius: " << px(10) << "px; padding: " << px(8) << "px " << px(12)
        << "px; min-height: " << px(30) << "px; font-size: " << px(15) << "px; }\n"
        << ".palette-entry:focus { border-color: " << accent << "; box-shadow: inset 0px 0px 0px 1px " << accent << "; }\n"
        << ".palette-hint { color: " << muted << "; font-size: " << px(12) << "px; padding: " << px(2) << "px " << px(4) << "px; }\n"
        << ".menu-row switch { min-height: " << px(20) << "px; min-width: " << px(36) << "px; border-radius: 999px; background-color: " << border << "; border: 1px solid " << border << "; }\n"
        << ".menu-row switch:checked { background-color: " << fg << "; border-color: " << fg << "; }\n"
        << ".menu-row switch slider { background-color: " << bg << "; border-radius: 999px; min-width: " << px(16) << "px; min-height: " << px(16) << "px; margin: 1px; border: none; }\n"
        << ".toggle-on { background-color: " << ok << "; color: " << on_ok << "; border-color: " << ok << "; }\n"
        << ".toggle-tor { background-color: " << tor << "; color: " << on_tor << "; border-color: " << tor << "; }\n"
        << ".toggle-warn { background-color: " << danger << "; color: " << on_danger << "; border-color: " << danger << "; }\n"
        << "#sec-badge { font-size: " << px(12) << "px; font-weight: 600; padding: " << px(2) << "px " << px(10) << "px; border: 1px solid transparent; border-radius: 999px; background-color: " << card << "; color: " << muted << "; }\n"
        << "#sec-badge { margin: 0px " << px(2) << "px 0px " << px(4) << "px; }\n"
        << ".sec-https { color: " << muted << "; }\n"
        << ".sec-local { color: " << muted << "; }\n"
        << ".sec-http { color: " << on_danger << "; background-color: " << danger << "; }\n"
        << "#url-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; caret-color: " << accent << "; border: 1px solid " << border << "; border-radius: 999px; padding: 0px " << px(16) << "px; min-height: " << px(34) << "px; }\n"
        // Focus ring: the one accent on the address bar.
        << "#url-entry:focus { border-color: " << accent << "; background-color: " << bg << "; box-shadow: inset 0px 0px 0px 1px " << accent << "; }\n"
        // Address text: Inter 15/500 (the chrome face, one step larger).
        << "#url-entry { font-family: 'Inter', 'Cantarell', 'Noto Sans', 'DejaVu Sans', sans-serif; font-size: " << px(15)
        << "px; font-weight: 500; min-height: " << px(34) << "px; }\n"
        // Text-only toolbar buttons (the command-bar toggle) read at the same size as the icons.
        << "#home-bar .icon-btn label { font-size: " << px(18) << "px; font-weight: 500; }\n"
        << "#privacy-btn .badge { margin-left: " << px(4) << "px; }\n"
        << "#load-bar trough { background-color: " << bg << "; min-height: 3px; border: none; }\n"
        << "#load-bar progress { background-color: " << accent << "; min-height: 3px; }\n"
        << "#privacy-panel { background-color: " << panel << "; border-left: 1px solid " << border << "; padding: " << px(10) << "px; }\n"
        << "#privacy-header { border-bottom: 1px solid " << border << "; padding-bottom: 6px; margin-bottom: 6px; }\n"
        << ".panel-title { color: " << fg << "; font-weight: bold; font-size: " << px(14) << "px; }\n"
        << ".panel-summary { color: " << fg << "; background-color: " << card << "; border: 1px solid " << border << "; padding: " << px(8) << "px; font-size: " << px(12) << "px; }\n"
        << ".panel-meta { color: " << muted << "; font-size: " << px(12) << "px; }\n"
        << ".theme-pill { background-color: " << card << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; border-radius: 999px; padding: " << px(4) << "px " << px(8) << "px; font-size: " << px(12) << "px; font-weight: 500; }\n"
        << ".theme-pill:hover, .theme-pill.theme-active { background-color: " << accent << "; color: " << accent_fg << "; border-color: " << accent << "; }\n"
        << "#find-bar { background-color: " << bar << "; border-top: 1px solid " << strong << "; padding: " << px(4) << "px " << px(8) << "px; }\n"
        << "#find-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; border: 1px solid " << border << "; padding: " << px(3) << "px " << px(8) << "px; }\n"
        // Every GTK menu (page and address-bar right-click menus, tab menu, submenus) and the drop-down list of <select>: the look of the menu popovers.
        // Without a compositor the corners show the menu colour; rounded corners need the see-through window GTK gives menus.
        << "window.popup { background-color: " << panel << "; }\n"
        << "window.popup.csd { background-color: transparent; }\n"
        << "window.popup.csd decoration { background-color: transparent; border: none; box-shadow: none; }\n"
        << "menu { background-color: " << panel << "; color: " << fg << "; border: 1px solid " << border << "; border-radius: " << px(12) << "px; padding: " << px(4) << "px; }\n"
        << "menu menuitem { background-color: transparent; background-image: none; color: " << fg << "; padding: 0px " << px(12) << "px; min-height: " << px(36) << "px; border: none; border-radius: " << px(8) << "px; }\n"
        << "menu menuitem:hover { background-color: " << card << "; color: " << fg << "; }\n"
        << "menu menuitem:disabled, menu menuitem:disabled:hover { background-color: transparent; color: alpha(" << muted << ", 0.6); }\n"
        << "menu menuitem accelerator { color: " << muted << "; font-size: " << px(12) << "px; }\n"
        << "menu menuitem arrow { color: " << muted << "; min-width: " << px(16) << "px; min-height: " << px(16) << "px; }\n"
        << "menu menuitem check, menu menuitem radio { min-width: " << px(16) << "px; min-height: " << px(16) << "px; margin-right: " << px(8) << "px; background-color: transparent; background-image: none; border: 1px solid " << muted << "; color: " << accent_fg << "; }\n"
        << "menu menuitem check { border-radius: " << px(4) << "px; }\n"
        << "menu menuitem radio { border-radius: 999px; }\n"
        << "menu menuitem check:checked, menu menuitem radio:checked { background-color: " << accent << "; border-color: " << accent << "; }\n"
        << "menu separator { background-color: " << border << "; min-height: 1px; margin: " << px(4) << "px " << px(8) << "px; padding: 0px; }\n"
        << "menu > arrow { background-color: " << panel << "; color: " << muted << "; min-height: " << px(16) << "px; }\n"
        << "window:not(.dialog) treeview.view { background-color: " << panel << "; color: " << fg << "; padding: " << px(8) << "px " << px(12) << "px; border: none; border-radius: 0px; }\n"
        << "window:not(.dialog) treeview.view:hover, window:not(.dialog) treeview.view:selected { background-color: " << card << "; color: " << fg << "; }\n"
        << "window:not(.dialog) treeview.view:disabled { color: alpha(" << muted << ", 0.6); }\n"
        << "window.popup scrolledwindow { background-color: " << panel << "; border: 1px solid " << border << "; }\n"
        << "modelbutton { color: " << fg << "; min-height: " << px(32) << "px; padding: 0px " << px(10) << "px; border-radius: " << px(8) << "px; }\n"
        << "modelbutton:hover { background-color: " << card << "; }\n"
        << "#tab-switcher { background-color: " << panel << "; border: 1px solid " << border << "; padding: " << px(14) << "px; }\n"
        << "#switch-title { color: " << accent << "; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << ".switch-card { background-color: " << card << "; background-image: none; color: " << fg << "; border: 2px solid " << border << "; padding: " << px(6) << "px; }\n"
        << ".switch-card.switch-sel, .switch-card:hover { border-color: " << accent << "; }\n"
        << "#site-bar { background-color: " << card << "; border-bottom: 1px solid " << border << "; padding: " << px(5) << "px " << px(8) << "px; }\n"
        << "#site-bar-lbl { color: " << fg << "; font-weight: bold; font-size: " << px(12) << "px; }\n"
        << "#site-bar-noask { color: " << muted << "; font-size: " << px(12) << "px; }\n"
        << "#cmd-bar { background-color: " << bg << "; border-top: 1px solid " << border << "; padding: " << px(4) << "px " << px(8) << "px; }\n"
        << "#cmd-prefix { color: " << accent << "; font-weight: bold; font-size: " << px(15) << "px; padding-right: 4px; }\n"
        << "#cmd-entry { background-color: " << bg << "; background-image: none; color: " << fg << "; caret-color: " << accent << "; border: none; padding: 2px 4px; font-weight: bold; }\n"
        << "#cmd-hint { color: " << muted << "; font-size: " << px(12) << "px; }\n"
        << "#toast-bar { background-color: " << card << "; border-top: 1px solid " << border << "; padding: " << px(8) << "px " << px(16) << "px; }\n"
        << "#toast-lbl { color: " << fg << "; font-weight: 500; font-size: " << px(13) << "px; }\n"
        << "scrollbar slider { background-color: " << border << "; min-width: 6px; min-height: 6px; }\n"
        << "scrollbar { background-color: transparent; border: none; }\n";
    css << "#win-row { background-color: " << bar << "; min-height: " << px(28) << "px; padding: 0px " << px(12) << "px; }\n"
        << "#win-btns .traffic { min-width: " << px(12) << "px; min-height: " << px(12) << "px; padding: 0px; margin: 0px " << px(4) << "px; border-radius: 999px; border: 1px solid alpha(#000000, 0.12); background-image: none; box-shadow: none; }\n"
        << "#win-btns .traffic-close { background-color: " << kTrafficClose << "; }\n"
        << "#win-btns .traffic-min { background-color: " << kTrafficMin << "; }\n"
        << "#win-btns .traffic-zoom { background-color: " << kTrafficZoom << "; }\n"
        << "#win-btns .traffic label { color: transparent; font-size: " << px(9) << "px; font-weight: 700; }\n"
        << "#win-btns:hover .traffic label { color: alpha(#000000, 0.55); }\n"
        << "#win-btns .traffic:active { opacity: 0.7; }\n"
        << "#win-btns .traffic:backdrop { background-color: " << border << "; border-color: " << border << "; }\n";
    // Motion: 120ms ease-out on controls, 160ms on popovers; none at all when the user reduces motion.
    if (animations_enabled()) {
        css << ".icon-btn, .plain-btn, .tab-item, .tab-close, .tab-mute, .menu-row, #url-entry, #sec-badge { transition: background-color 120ms ease-out, color 120ms ease-out,"
            << " border-color 120ms ease-out, box-shadow 120ms ease-out, opacity 120ms ease-out; }\n"
            // New tab: the opacity fade runs with the 180ms revealer slide (open_tab).
            << ".tab-item { transition: background-color 120ms ease-out, color 120ms ease-out, border-color 120ms ease-out,"
            << " box-shadow 120ms ease-out, opacity 180ms ease-out; }\n"
            << ".tab-item.tab-new { opacity: 0; }\n"
            << "popover, popover.menu-popover { transition: opacity 160ms ease-out; }\n"
            << "#win-btns .traffic, #win-btns .traffic label { transition: background-color 120ms ease-out, color 120ms ease-out, opacity 120ms ease-out; }\n";
        if (cfg.suggestion_animation_enabled) {
            css << ".suggest-row { transition: background-color 120ms ease-out, color 120ms ease-out, border-color 120ms ease-out, opacity 160ms ease-out; }\n"
                << ".suggest-row.suggest-new { opacity: 0; }\n";
        } else {
            css << "popover.suggest-popover, .suggest-row { transition: none; }\n";
        }
    } else {
        css << ".icon-btn, .plain-btn, .tab-item, .tab-close, .tab-mute, .menu-row, #url-entry, #sec-badge, popover, popover.menu-popover,"
            << " #win-btns .traffic, #win-btns .traffic label, .suggest-row { transition: none; }\n";
    }
    if (layout_on) css << build_beta_css(cfg, pal, tc, px);
    css << corners::gtk_css(cfg.corner_style, cfg.ui_scale, reskin_control_radius(cfg), cfg.beta.get(beta::kTabStyle) != "classic");
    return css.str();
}

// ==================== SMALL STRING AND GTK HELPERS ====================
std::string trim_ws(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    size_t j = s.size();
    while (j > i && std::isspace(static_cast<unsigned char>(s[j - 1]))) --j;
    return s.substr(i, j - i);
}

void clear_container(GtkWidget* container) {
    if (!container) return;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(container));
    for (GList* it = kids; it != nullptr; it = it->next) {
        gtk_widget_destroy(static_cast<GtkWidget*>(it->data));
    }
    g_list_free(kids);
}

std::string normalize_user_input(const std::string& raw, const UserConfig& cfg) { return normalize_browser_input(raw, cfg); }

void finish_scheme_with_string(WebKitURISchemeRequest* req, const std::string& body, const char* mime) {
    char* copy = static_cast<char*>(g_malloc(body.size() + 1));
    if (!body.empty()) std::memcpy(copy, body.data(), body.size());
    copy[body.size()] = '\0';
    GInputStream* stream = g_memory_input_stream_new_from_data(copy, static_cast<gssize>(body.size()), g_free);
    webkit_uri_scheme_request_finish(req, stream, static_cast<gint64>(body.size()), mime);
    g_object_unref(stream);
}

// The cached icon of `host` as an image widget `side` px wide, or nullptr when there is none (or it cannot be read).
GtkWidget* favicon_image(const std::string& root, const std::string& host, int side) {
    if (!favicon_cache::has(root, host)) return nullptr;
    GError* err = nullptr;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file_at_scale(favicon_cache::path_for(root, host).string().c_str(), side, side, 1, &err);
    if (err) g_error_free(err);
    if (!pb) return nullptr;
    GtkWidget* img = gtk_image_new_from_pixbuf(pb);
    g_object_unref(pb);  // the image keeps its own reference
    return img;
}

GtkWidget* make_wrapped_lbl(const std::string& text, const char* css_cls, int max_chars = 44) {
    GtkWidget* l = gtk_label_new(text.c_str());
    if (css_cls && *css_cls) gtk_style_context_add_class(gtk_widget_get_style_context(l), css_cls);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(l), 0.0f);
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(l), 1);
    gtk_label_set_line_wrap_mode(reinterpret_cast<GtkLabel*>(l), 2);
    gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(l), max_chars);
    return l;
}

std::string origin_of_url(const std::string& raw) {
    size_t pos = raw.find("://");
    if (pos == std::string::npos) return {};
    size_t start = pos + 3;
    size_t end = raw.find_first_of("/?#", start);
    std::string host = (end == std::string::npos) ? raw.substr(start) : raw.substr(start, end - start);
    std::string scheme = raw.substr(0, pos);
    for (char& c : scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (host.empty()) return {};
    return scheme + "://" + host;
}

std::string path_to_file_uri(const fs::path& p) {
    std::string s = fs::absolute(p).generic_string();
    std::string out = "file://";
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
            out += buf;
        }
    }
    return out;
}

std::string strip_ctrl_chars(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f;
    }), s.end());
    return s;
}

std::string extract_json_string_field(const std::string& json, const std::string& key) {
    const std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return {};
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return {};
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    if (i >= json.size() || json[i] != '"') return {};
    ++i;
    std::string val;
    while (i < json.size()) {
        char ch = json[i++];
        if (ch == '\\' && i < json.size()) {
            char esc = json[i++];
            if (esc == 'n') val.push_back('\n');
            else if (esc == 'r') val.push_back('\r');
            else if (esc == 't') val.push_back('\t');
            else val.push_back(esc);
        } else if (ch == '"') {
            return val;
        } else {
            val.push_back(ch);
        }
    }
    return {};
}

int extract_json_int_field(const std::string& json, const std::string& key, int fallback = 0) {
    const std::string pat = "\"" + key + "\"";
    size_t k = json.find(pat);
    if (k == std::string::npos) return fallback;
    size_t col = json.find(':', k + pat.size());
    if (col == std::string::npos) return fallback;
    size_t i = col + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    size_t j = i;
    if (j < json.size() && (json[j] == '-' || json[j] == '+')) ++j;
    while (j < json.size() && std::isdigit(static_cast<unsigned char>(json[j]))) ++j;
    if (j == i) return fallback;
    try { return std::stoi(json.substr(i, j - i)); } catch (...) { return fallback; }
}

// ==================== WINDOW SPAWN AND ALIVE FLAG ====================
// Starts another window of this browser: the same binary with `url`, detached (double fork, so nothing is
// left to reap and the new window outlives this one). Only async-signal-safe calls run between the forks.
bool spawn_browser_window(const std::string& url) {
#if defined(_WIN32)
    (void)url;
    return false;
#else
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return false;
    std::string exe(buf, static_cast<size_t>(n));
    const std::string deleted = " (deleted)";  // the binary was replaced by an update while running
    if (exe.size() > deleted.size() && exe.compare(exe.size() - deleted.size(), deleted.size(), deleted) == 0)
        exe.resize(exe.size() - deleted.size());
    if (::access(exe.c_str(), X_OK) != 0) return false;
    std::string arg = (url.empty() || url[0] == '-') ? std::string("perow://home/") : url;
    char* argv[] = {exe.data(), arg.data(), nullptr};
    const pid_t child = ::fork();
    if (child < 0) return false;
    if (child == 0) {
        ::setsid();
        const pid_t grand = ::fork();
        if (grand != 0) ::_exit(grand < 0 ? 1 : 0);
        ::execv(exe.c_str(), argv);
        ::_exit(127);
    }
    int status = 0;
    if (::waitpid(child, &status, 0) < 0) return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

// Runs xdg-open on a path or address, detached (same double fork as the AI folder button).
void open_path_detached(const std::string& path) {
#if !defined(_WIN32)
    const pid_t child = ::fork();
    if (child == 0) {
        ::setsid();
        if (::fork() != 0) ::_exit(0);
        char* argv[] = {const_cast<char*>("xdg-open"), const_cast<char*>(path.c_str()), nullptr};
        ::execvp("xdg-open", argv);
        ::_exit(127);
    } else if (child > 0) {
        int st = 0;
        ::waitpid(child, &st, 0);
    }
#else
    (void)path;
#endif
}

// ==================== RECENTLY CLOSED TABS (kept across restarts) ====================
// One store per process, saved to <profile>/closed_tabs.txt (owner-only) after every change.
ClosedTabsStore g_closed_tabs;
std::string g_closed_tabs_path;

// Never stored: private (isolated / Tor) tabs, and every address that is not an ordinary web or file address (no internal
// pages at all, no goudp:// chats): reopening them is pointless and some show secrets.
bool closed_tab_storable(const std::string& uri, bool isolated, bool tor) {
    if (isolated || tor) return false;
    return ui_life::closed_tab_address_ok(uri);  // [life] item 1: http, https and file only
}

// [life] item 1: the list is written to disk only while the user keeps tabs across restarts (restore_tabs); otherwise it
// lives in memory only and the file is removed. Set once at start-up; the setting message re-checks it.
const UserConfig* g_closed_tabs_cfg = nullptr;
bool closed_tabs_may_persist() {
    return g_closed_tabs_cfg && ui_life::closed_tabs_may_persist(g_closed_tabs_cfg->restore_tabs, g_closed_tabs_cfg->tor_whole_browser);
}

void closed_tabs_save() {
    if (g_closed_tabs_path.empty()) return;
    std::error_code ec;
    if (!closed_tabs_may_persist() || (g_closed_tabs.items().empty() && g_closed_tabs.windows().empty())) {
        fs::remove(g_closed_tabs_path, ec);  // memory only, or nothing left to remember: no file stays
        return;
    }
    fs::create_directories(fs::path(g_closed_tabs_path).parent_path(), ec);
    {
        std::ofstream create(g_closed_tabs_path, std::ios::binary | std::ios::trunc);  // created, then closed to restrict it
    }
    fs::permissions(g_closed_tabs_path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
    std::ofstream out(g_closed_tabs_path, std::ios::binary | std::ios::trunc);
    out << g_closed_tabs.serialize();
}

void closed_tabs_load(const std::string& root, const UserConfig& cfg) {
    g_closed_tabs_path = (fs::path(root) / "closed_tabs.txt").string();
    g_closed_tabs_cfg = &cfg;
    if (!closed_tabs_may_persist()) {  // [life] item 1: a file left by an older version or an earlier setting goes now
        std::error_code ec;
        fs::remove(g_closed_tabs_path, ec);
        return;
    }
    std::ifstream in(g_closed_tabs_path, std::ios::binary);
    if (!in) return;
    g_closed_tabs = ClosedTabsStore::parse(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    // Older versions also stored internal pages: drop them now (the list keeps only web and file addresses).
    ClosedTabsStore kept;
    for (auto it = g_closed_tabs.items().rbegin(); it != g_closed_tabs.items().rend(); ++it)
        if (ui_life::closed_tab_address_ok(it->url)) kept.push(*it);
    for (auto it = g_closed_tabs.windows().rbegin(); it != g_closed_tabs.windows().rend(); ++it) {
        std::vector<ClosedTab> w;
        for (const auto& t : *it) if (ui_life::closed_tab_address_ok(t.url)) w.push_back(t);
        kept.push_window(std::move(w));
    }
    g_closed_tabs = std::move(kept);
}

// ==================== FIND BAR STATE (match case, "3 of 12") ====================
// WebKit reports only the number of matches, not their positions, so the current index is kept here and follows
// next / previous. There is no whole-word option: WebKit cannot do it and a control that cannot work is worse than none.
struct FindUi {
    GtkWidget* count_label = nullptr;
    GtkWidget* case_btn = nullptr;
    FindOptions opts;
    std::string last_text;
    guint last_flags = 0;
    WebKitWebView* last_view = nullptr;
    unsigned current = 0, total = 0;
    bool counted = false;  // [keys] find fix: false until WebKit has reported the number of matches for the last search
    bool from_selection = false;  // the text came from the page selection: the label shows the number only
    bool seeding = false;         // the field is being filled from the selection, not typed into
    unsigned searches = 0;        // counts find_in_page calls, so a late selection never replaces a newer search
    GtkWidget* select_on_count = nullptr;  // the field, when its new text has to be selected again after the count
};
FindUi g_find;

void find_ui_refresh() {
    if (!g_find.count_label) return;
    const std::string label = g_find.last_text.empty() ? std::string()
        : g_find.from_selection ? find_seed::count_only_text(g_find.counted, g_find.total)
        : find_label_text(g_find.counted, g_find.current, g_find.total);
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_find.count_label), label.c_str());
}

// Selects the whole find text, so that typing replaces it. WebKit takes this selection away when it selects a match.
void find_select_text(GtkWidget* entry) {
    if (gtk_window_get_focus(reinterpret_cast<GtkWindow*>(gtk_widget_get_toplevel(entry))) == entry)
        gtk_editable_select_region(reinterpret_cast<GtkEditable*>(entry), 0, -1);
}

void ensure_find_signals(WebKitFindController* fc) {
    if (!fc || g_object_get_data(fc, "pw-find-signals")) return;
    g_object_set_data(fc, "pw-find-signals", reinterpret_cast<gpointer>(static_cast<intptr_t>(1)));
    // [keys] find fix: webkit_find_controller_search reports its count with "found-text" (it never emits "counted-matches",
    // which belongs to webkit_find_controller_count_matches), so both signals feed the same handler. An unknown count
    // (G_MAXUINT) leaves the label as it is.
    auto on_count = +[](WebKitFindController*, guint n, gpointer) {
        unsigned total = g_find.total;
        if (!find_total_from_webkit(n, &total)) return;
        g_find.total = total;
        g_find.counted = true;
        if (total == 0) g_find.current = 0;
        else if (g_find.current < 1) g_find.current = 1;
        else if (g_find.current > total) g_find.current = total;
        find_ui_refresh();
        if (GtkWidget* entry = std::exchange(g_find.select_on_count, nullptr)) find_select_text(entry);
    };
    horeyeus_signal_connect(fc, "found-text", reinterpret_cast<GCallback>(on_count), nullptr);
    horeyeus_signal_connect(fc, "counted-matches", reinterpret_cast<GCallback>(on_count), nullptr);
    horeyeus_signal_connect(fc, "failed-to-find-text", reinterpret_cast<GCallback>(+[](WebKitFindController*, gpointer) {
        g_find.total = 0;
        g_find.current = 0;
        g_find.counted = true;
        find_ui_refresh();
    }), nullptr);
}

// ==================== PER-SITE PREFERENCES (zoom memory) ====================
// <profile>/site_prefs.ini, owner-only. Isolated and Tor tabs neither read nor write it.
SitePrefs g_site_prefs;
std::string g_site_prefs_path;

void site_prefs_save() {
    if (!g_site_prefs_path.empty()) g_site_prefs.save_file(g_site_prefs_path);  // keeps what other windows changed
}

void site_prefs_load(const std::string& root) {
    g_site_prefs_path = (fs::path(root) / "site_prefs.ini").string();
    g_site_prefs.load_file(g_site_prefs_path);
}

// Set by BrowserApp::init_ui: sends the current download list to every open downloads tab. force=false is
// throttled to about 4 per second (progress); every state change passes force=true.
std::function<void(bool)> g_downloads_push;

// Total size and speed of the running downloads (id -> live numbers), for the downloads page. Memory only.
DownloadLiveMap g_download_live;
std::map<uint64_t, std::pair<gint64, uint64_t>> g_download_sample;  // id -> time (monotonic us) and bytes of the last sample
std::set<uint64_t> g_download_private;  // downloads that ran in an isolated or Tor tab's own context (never retried elsewhere)
void download_live_forget(uint64_t id) { g_download_live.erase(id); g_download_sample.erase(id); }

std::shared_ptr<std::atomic<bool>>& app_alive_flag() {
    static auto* flag = new std::shared_ptr<std::atomic<bool>>(std::make_shared<std::atomic<bool>>(true));
    return *flag;
}

// ==================== PAGE SCRIPT HELPERS (forced dark mode, scroll restore) ====================
// Evaluates a script in a view and tells the result when it is the boolean true. The view is handed back from the
// finished call (WebKit keeps it alive until then); nothing is called after the app is gone.
void eval_js_bool(WebKitWebView* view, const std::string& js, std::function<void(WebKitWebView*, bool)> done) {
    struct Ctx { std::shared_ptr<std::atomic<bool>> alive; std::function<void(WebKitWebView*, bool)> done; };
    auto* c = new Ctx{app_alive_flag(), std::move(done)};
    webkit_web_view_evaluate_javascript(
        view, js.c_str(), -1, nullptr, nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(d));
            auto* v = reinterpret_cast<WebKitWebView*>(src);
            GError* err = nullptr;
            JSCValue* val = webkit_web_view_evaluate_javascript_finish(v, res, &err);
            if (err) g_error_free(err);
            const bool yes = val && jsc_value_is_boolean(val) && jsc_value_to_boolean(val);
            if (val) g_object_unref(val);
            if (!ctx->alive || !ctx->alive->load()) return;
            if (ctx->done) ctx->done(v, yes);
        }, c);
}

// Runs a script in the page and hands back what it evaluated to as text: `has_value` is false for null, undefined or an error.
void eval_js_text(WebKitWebView* view, const std::string& js, std::function<void(WebKitWebView*, bool has_value, std::string)> done) {
    struct Ctx { std::shared_ptr<std::atomic<bool>> alive; std::function<void(WebKitWebView*, bool, std::string)> done; };
    auto* c = new Ctx{app_alive_flag(), std::move(done)};
    webkit_web_view_evaluate_javascript(
        view, js.c_str(), -1, nullptr, nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(d));
            auto* v = reinterpret_cast<WebKitWebView*>(src);
            GError* err = nullptr;
            JSCValue* val = webkit_web_view_evaluate_javascript_finish(v, res, &err);
            if (err) g_error_free(err);
            bool has = false;
            std::string text;
            if (val && !jsc_value_is_null(val) && !jsc_value_is_undefined(val)) {
                if (gchar* s = jsc_value_to_string(val)) { text = s; g_free(s); has = true; }
            }
            if (val) g_object_unref(val);
            if (!ctx->alive || !ctx->alive->load()) return;
            if (ctx->done) ctx->done(v, has, std::move(text));
        }, c);
}

// [fix4] 3: page titles of the history rows, in memory only (never written to disk), bounded; see ui_fix4::HistoryTitles.
static ui_fix4::HistoryTitles g_history_titles;

// Memory-only state that belongs to one view: scroll offsets seen per page address, and whether the navigation now
// under way is a back/forward step. Freed with the view; never written to disk.
struct TabExtra {
    std::map<std::string, int> scroll;
    bool back_forward = false;
    // Memory saver: when the tab was last the one shown (steady-clock seconds, 0 = not yet seen), and whether its page is
    // unloaded. An unloaded view shows about:blank; `state` keeps its back/forward list for the wake-up.
    int64_t last_active = 0;
    int64_t last_pw_ms = 0;       // password-generate: from the page, rate limit
    int64_t last_gesture_ms = 0;  // [save] A81: gesture:* from the page, rate limit (one per 300 ms)
    int64_t picker_until_ms = 0;  // the element picker was started from the menu: hide-element: is accepted until then
    bool sleeping = false;
    bool lazy = false;  // [life] A76: restored from a session and never loaded yet; tab->uri is its pending address
    WebKitWebViewSessionState* state = nullptr;
    TabExtra() = default;
    TabExtra(const TabExtra&) = delete;
    TabExtra& operator=(const TabExtra&) = delete;
    ~TabExtra() { if (state) webkit_web_view_session_state_unref(state); }
};
int64_t memory_saver_now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
TabExtra& tab_extra(WebKitWebView* view) {
    auto* e = static_cast<TabExtra*>(g_object_get_data(view, "pw-extra"));
    if (!e) {
        e = new TabExtra;
        g_object_set_data_full(view, "pw-extra", e, +[](gpointer p) { delete static_cast<TabExtra*>(p); });
    }
    return *e;
}

// Memory saver wake-up: put the unloaded view's history back and show its page again (restore_session_state, then the
// current item; a plain load of the remembered address when the state or item is missing).
void memory_saver_wake(BrowserTab* tab) {
    if (!tab || !tab->web_view) return;
    TabExtra& ex = tab_extra(tab->web_view);
    if (!ex.sleeping) return;
    ex.sleeping = false;
    if (tab->tab_box) gtk_style_context_remove_class(gtk_widget_get_style_context(tab->tab_box), "tab-asleep");  // [gaps] A77
    ex.last_active = memory_saver_now();
    ex.back_forward = true;  // the scroll position of the page comes back as after Back
    if (ex.state) {
        webkit_web_view_restore_session_state(tab->web_view, ex.state);
        webkit_web_view_session_state_unref(ex.state);
        ex.state = nullptr;
        if (WebKitBackForwardList* bfl = webkit_web_view_get_back_forward_list(tab->web_view))
            if (WebKitBackForwardListItem* item = webkit_back_forward_list_get_current_item(bfl)) {
                webkit_web_view_go_to_back_forward_list_item(tab->web_view, item);
                return;
            }
    }
    if (!tab->uri.empty()) webkit_web_view_load_uri(tab->web_view, tab->uri.c_str());
}

// [life] A77: the one place that unloads a view (the idle timer and the tab menu both call it): the history is kept as
// session state, the view shows about:blank, tab->uri and the title stay. The caller has made all the checks.
void memory_saver_put_to_sleep(BrowserTab* tab) {
    if (!tab || !tab->web_view) return;
    TabExtra& ex = tab_extra(tab->web_view);
    if (ex.sleeping) return;
    ex.state = webkit_web_view_get_session_state(tab->web_view);
    ex.sleeping = true;
    if (tab->tab_box) gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_box), "tab-asleep");  // [gaps] A77: dimmed label
    webkit_web_view_load_uri(tab->web_view, "about:blank");  // frees the page; tab->uri and the title stay for the strip and sessions
}
// [fix3] 4: true while a session is restored with a selected tab other than the first: no tab counts as the shown one yet.
bool g_restore_defer_shown = false;
// [life] A76: the address a session file holds for a tab. A tab that was never loaded keeps its pending address (its view
// shows nothing, or about:blank after an unload), never about:blank.
std::string life_session_address(BrowserTab* t) {
    if (!t) return std::string();
    const bool lazy = t->web_view && tab_extra(t->web_view).lazy;
    const gchar* vu = t->web_view ? webkit_web_view_get_uri(t->web_view) : nullptr;
    return ui_life::session_address(t->uri, lazy ? t->uri : std::string(), lazy, vu ? vu : "");
}

// ==================== ALL OPEN TABS (perow://tabs/) ====================
// The tab the page was last opened from: while the page is read, the shown tab is the page itself.
uint64_t g_tabs_page_from = 0;

// The rows of the page: the tabs of this window in strip order, without `self`, the tab that shows the page.
std::vector<tabs_page::TabRow> tabs_page_rows(const std::vector<std::unique_ptr<BrowserTab>>& tabs, const BrowserTab* current,
                                              const BrowserTab* self, bool whole_tor) {
    std::vector<tabs_page::TabRow> rows;
    for (const auto& t : tabs) {
        if (t.get() == self) continue;
        tabs_page::TabRow r;
        r.id = t->tab_id;
        r.url = life_session_address(t.get());
        r.kind = tabs_page::classify(r.url, t->isolated, t->tor_enabled || whole_tor, t->udp != nullptr);
        r.title = !t->custom_title.empty() ? t->custom_title
                  : r.kind == tabs_page::Kind::Page ? tabs_page::page_name(r.url) : t->title;
        r.pinned = t->pinned;
        r.muted = t->muted;
        r.unloaded = t->web_view && tab_extra(t->web_view).sleeping;
        r.playing = t->web_view && webkit_web_view_is_playing_audio(t->web_view) != 0;
        r.current = current == self ? t->tab_id == g_tabs_page_from : t.get() == current;
        rows.push_back(tabs_page::private_row(std::move(r)));
    }
    return rows;
}

// "All open tabs": selects the tab that already shows the page and builds its list again, else opens one.
void show_tabs_page(BrowserApp* app, const std::vector<std::unique_ptr<BrowserTab>>& tabs) {
    const auto shows_page = [](const BrowserTab* t) { return t && t->uri.rfind("perow://tabs", 0) == 0; };
    const BrowserTab* from = app->active_tab();
    if (from && !shows_page(from)) g_tabs_page_from = from->tab_id;
    for (const auto& t : tabs) {
        if (!shows_page(t.get())) continue;
        app->select_tab(t.get());
        app->load_uri_in_tab(t.get(), "perow://tabs/");
        return;
    }
    app->open_tab("perow://tabs/", true);
}
// A page with typed-in text (fields changed from their defaults, editable areas) stays loaded.
const char* memory_saver_unsaved_js() {
    return "(function(){try{var e=document.querySelectorAll('input,textarea,[contenteditable]');for(var i=0;i<e.length;i++){var x=e[i];"
           "if(x.tagName==='INPUT'){var t=(x.type||'text').toLowerCase();if(t==='checkbox'||t==='radio'){if(x.checked!==x.defaultChecked)return true;}"
           "else if(t!=='hidden'&&t!=='submit'&&t!=='button'&&t!=='reset'&&t!=='image'&&x.value!==x.defaultValue)return true;}"
           "else if(x.tagName==='TEXTAREA'){if(x.value!==x.defaultValue)return true;}"
           "else if(x.isContentEditable&&(x.textContent||'').trim().length>0)return true;}return false;}catch(_){return true;}})()";
}

// Forced dark mode: the browser decides per page (guard script) and then adds or removes one style sheet.
bool g_force_dark_on = false;

std::string force_dark_apply_js() {
    return "(function(){try{var D=document;if(window.__horeyeusFD)return;var css=" +
           content_scripts_detail::js_literal(force_dark_css()) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);window.__horeyeusFD=sh;return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);window.__horeyeusFD=s;}catch(_){}})()";
}
std::string force_dark_remove_js() {
    return "(function(){try{var h=window.__horeyeusFD;if(!h)return;"
           "if(typeof CSSStyleSheet!=='undefined'&&h instanceof CSSStyleSheet){document.adoptedStyleSheets=document.adoptedStyleSheets.filter(function(x){return x!==h;});}"
           "else if(h.parentNode){h.parentNode.removeChild(h);}window.__horeyeusFD=null;}catch(_){}})()";
}

// Only ordinary web pages are ever darkened: never perow://, goudp://, go:// or local files.
void force_dark_apply_to_view(WebKitWebView* view) {
    if (!view) return;
    const gchar* u = webkit_web_view_get_uri(view);
    if (!u || !is_web_uri(u)) return;
    eval_js_bool(view, force_dark_guard_js(), [](WebKitWebView* v, bool apply) {
        if (!apply || !g_force_dark_on) return;
        const gchar* now = webkit_web_view_get_uri(v);
        if (!now || !is_web_uri(now)) return;
        webkit_web_view_evaluate_javascript(v, force_dark_apply_js().c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    });
}

// A user script that runs only on web pages (the shared user scripts also reach built-in pages).
std::string web_pages_only_js(const std::string& script) {
    return "if(/^https?:$/.test(location.protocol)){" + script + "\n}";
}

// Collects the string members of a JSON object text ("" for anything else: not an object, other value types, too deep).
bool json_string_members(const std::string& payload, std::map<std::string, std::string>& out, size_t max_bytes = 4096) {
    passkeys::Json j;
    if (payload.size() > max_bytes || !passkeys::json_parse(payload, j, 4) || !j.is_object()) return false;
    for (const auto& m : j.members) {
        if (!m.second.is_string()) return false;
        out[m.first] = m.second.string;
    }
    return true;
}

// Adds one style sheet to the page (the page's own policy cannot stop an adopted sheet). Used for hidden elements.
std::string site_css_js(const std::string& css) {
    return "(function(){try{var D=document,css=" + content_scripts_detail::js_literal(css) +
           ";try{var sh=new CSSStyleSheet();sh.replaceSync(css);D.adoptedStyleSheets=D.adoptedStyleSheets.concat([sh]);return;}catch(_){}"
           "var s=D.createElement('style');s.textContent=css;(D.head||D.documentElement).appendChild(s);}catch(_){}})()";
}

// The badge sits in a clear event box (g_sec_box) so it can be clicked; layout code moves and hides the box.
GtkWidget* g_sec_box = nullptr;
GtkWidget* sec_w(GtkWidget* badge) { return g_sec_box ? g_sec_box : badge; }

// Page info target, picked at the click and checked again when the page is served.
std::string g_page_info_target;
page_facts::Certificate g_page_info_certificate;
int g_page_info_cookies = 0;
bool g_page_info_failed = false, g_page_info_private = false, g_page_info_tor = false;

// Subject, issuer and end date of the certificate of a loaded https page (empty when unknown). GLib names are looked up
// at run time.
page_facts::Certificate certificate_for(WebKitWebView* view) {
    page_facts::Certificate out;
    if (!view) return out;
    GTlsCertificate* cert = nullptr;
    guint errors = 0;
    if (!webkit_web_view_get_tls_info(view, &cert, &errors) || !cert) return out;
    using NameFn = char* (*)(GTlsCertificate*);
    using DateFn = void* (*)(GTlsCertificate*);  // returns a GDateTime the caller owns
    using UnixFn = gint64 (*)(void*);
    using UnrefFn = void (*)(void*);
    const auto subj = reinterpret_cast<NameFn>(dlsym(RTLD_DEFAULT, "g_tls_certificate_get_subject_name"));
    const auto iss = reinterpret_cast<NameFn>(dlsym(RTLD_DEFAULT, "g_tls_certificate_get_issuer_name"));
    const auto until = reinterpret_cast<DateFn>(dlsym(RTLD_DEFAULT, "g_tls_certificate_get_not_valid_after"));
    const auto to_unix = reinterpret_cast<UnixFn>(dlsym(RTLD_DEFAULT, "g_date_time_to_unix"));
    const auto unref = reinterpret_cast<UnrefFn>(dlsym(RTLD_DEFAULT, "g_date_time_unref"));
    if (subj) if (char* c = subj(cert)) { out.subject = c; g_free(c); }
    if (iss) if (char* c = iss(cert)) { out.issuer = c; g_free(c); }
    if (until && to_unix && unref) if (void* when = until(cert)) { out.valid_until = to_unix(when); unref(when); }
    if (out.subject.size() > 1000) out.subject.resize(1000);
    if (out.issuer.size() > 1000) out.issuer.resize(1000);
    out.problems = errors != 0;
    return out;
}

// View source: the text of the last page asked for. Memory only, replaced by the next request, 5 MB at most.
std::string g_source_url, g_source_text;
// [keys] A85 / A87 / A95: session-only toggles and the address shown on perow://qr/ (memory only, never written to disk)
bool g_caret_browsing = false, g_zoom_text_only = false;
// [keys] A31 link address on hover and B60 zoom chip: widgets built in init_ui, reused from the existing toast / badge looks
GtkWidget *g_link_bar = nullptr, *g_link_lbl = nullptr, *g_zoom_box = nullptr, *g_zoom_chip = nullptr;
void keys_zoom_chip_set(double zoom, double default_zoom) {
    if (!g_zoom_box || !g_zoom_chip) return;
    const std::string txt = zoom_chip_text(zoom, default_zoom);
    if (txt.empty()) { gtk_widget_hide(g_zoom_box); return; }
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_zoom_chip), txt.c_str());
    // [fix2] 2: g_zoom_box is no_show_all, and gtk_widget_show_all() returns at once for such a widget, so the chip was never
    // shown. Show the label and the box themselves.
    gtk_widget_show(g_zoom_chip);
    gtk_widget_show(g_zoom_box);
}
std::string g_qr_url;
void keys_apply_view_settings(WebKitSettings* st) {
    if (!st) return;
    webkit_settings_set_enable_caret_browsing(st, g_caret_browsing ? 1 : 0);
    webkit_settings_set_zoom_text_only(st, g_zoom_text_only ? 1 : 0);
}
constexpr size_t kSourceCap = 5u * 1024u * 1024u;

// Only ordinary web and file pages show their source. Built-in pages hold passwords, passkeys, accounts and AI chats,
// and goudp pages are encrypted chats, so they are refused.
bool source_viewable(const std::string& url) {
    return url.size() < 2048 && (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 || url.rfind("file://", 0) == 0);
}

// Named sessions live in <data_root>/sessions. Only ordinary web and file tabs are saved: never isolated, Tor,
// goudp or built-in pages, so a session file holds nothing a private tab or a vault page showed.
std::string sessions_dir() { return (std::filesystem::path(UserConfig::data_root_dir()) / "sessions").string(); }
bool session_url_ok(const std::string& u) {
    return u.size() < 4096 && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0);
}

// Cookie manager. The site key of a cookie is its domain without leading dots and "www.", lower-case.
std::string cookie_site_key(const char* domain) {
    std::string d = domain ? domain : "";
    while (!d.empty() && d.front() == '.') d.erase(d.begin());
    for (auto& ch : d) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (d.rfind("www.", 0) == 0) d.erase(0, 4);
    return d;
}
bool cookie_domain_under(const std::string& key, const std::string& site) {
    return key == site || (key.size() > site.size() && key.compare(key.size() - site.size(), site.size(), site) == 0 &&
                           key[key.size() - site.size() - 1] == '.');
}

// Spell checking follows Settings -> Writing on the shared and on every private context.
void apply_spell_to_context(WebKitWebContext* ctx, const UserConfig& cfg) {
    if (!ctx) return;
    webkit_web_context_set_spell_checking_enabled(ctx, cfg.spell_check ? 1 : 0);
    if (!cfg.spell_check) return;
    const std::vector<std::string> langs = cfg.spell_check_language_list();
    std::vector<const gchar*> list;
    for (const auto& l : langs) list.push_back(l.c_str());
    list.push_back(nullptr);
    webkit_web_context_set_spell_checking_languages(ctx, list.data());
}

// Filter list (Settings -> Privacy): the user's own EasyList-format file, turned into WebKit content rules and kept
// in <data_root>/filters. Nothing is downloaded. g_filter is added to every tab's content manager by rebuild_user_scripts.
WebKitUserContentFilter* g_filter = nullptr;
std::function<void(bool changed, const std::string& message)> g_filter_loaded;  // set by init_ui (private access)
uint64_t g_filter_generation = 0;

void filter_list_reload(const UserConfig& cfg) {
    const uint64_t gen = ++g_filter_generation;
    if (!cfg.adblock_enabled || !cfg.filter_list_file_exists()) {
        const bool had = g_filter != nullptr;
        if (g_filter) { webkit_user_content_filter_unref(g_filter); g_filter = nullptr; }
        if (g_filter_loaded && had) g_filter_loaded(true, cfg.adblock_enabled ? "Filter list: file not found, blocking is off." : "");
        else if (g_filter_loaded && cfg.adblock_enabled) g_filter_loaded(false, "Filter list: choose a file that exists in Settings -> Privacy.");
        return;
    }
    const std::string path = cfg.filter_list_path;
    const std::string store_dir = (std::filesystem::path(UserConfig::data_root_dir()) / "filters").string();
    std::thread([path, store_dir, gen]() {
        struct Done { std::string json, store_dir, error; size_t rules = 0, skipped = 0; uint64_t gen = 0; std::shared_ptr<std::atomic<bool>> alive; };
        auto* done = new Done;
        done->gen = gen;
        done->store_dir = store_dir;
        done->alive = app_alive_flag();
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec || size > 20u * 1024u * 1024u) {
            done->error = ec ? "The filter list could not be read." : "The filter list is larger than 20 MB.";
        } else {
            std::ifstream in(path, std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            done->json = abp_to_content_rules_json(text, 50000, &done->skipped);
            done->rules = count_rules(done->json);
            if (done->rules == 0) done->error = "The filter list holds no rules this browser can use.";
        }
        g_idle_add(+[](gpointer d) -> gboolean {
            std::unique_ptr<Done> dn(static_cast<Done*>(d));
            if (!dn->alive || !dn->alive->load() || dn->gen != g_filter_generation) return 0;
            if (!dn->error.empty()) { if (g_filter_loaded) g_filter_loaded(false, dn->error); return 0; }
            std::error_code mk;
            std::filesystem::create_directories(dn->store_dir, mk);
            WebKitUserContentFilterStore* store = webkit_user_content_filter_store_new(dn->store_dir.c_str());
            GBytes* bytes = g_bytes_new(dn->json.data(), dn->json.size());
            struct Save { WebKitUserContentFilterStore* store; size_t rules, skipped; uint64_t gen; std::shared_ptr<std::atomic<bool>> alive; };
            webkit_user_content_filter_store_save(store, "perow-list", bytes, nullptr, +[](GObject*, GAsyncResult* res, gpointer sd) {
                std::unique_ptr<Save> sv(static_cast<Save*>(sd));
                GError* err = nullptr;
                WebKitUserContentFilter* f = webkit_user_content_filter_store_save_finish(sv->store, res, &err);
                const std::string msg = err && err->message ? err->message : "";
                if (err) g_error_free(err);
                if (!sv->alive || !sv->alive->load() || sv->gen != g_filter_generation) {
                    if (f) webkit_user_content_filter_unref(f);
                    return;
                }
                if (!f) {
                    if (g_filter_loaded) g_filter_loaded(false, "The filter list was refused: " + (msg.empty() ? std::string("unknown error") : msg));
                    return;
                }
                if (g_filter) webkit_user_content_filter_unref(g_filter);
                g_filter = f;
                if (g_filter_loaded)
                    g_filter_loaded(true, "Filter list loaded: " + std::to_string(sv->rules) + " rules" +
                                              (sv->skipped ? ", " + std::to_string(sv->skipped) + " not supported" : std::string()));
            }, new Save{store, dn->rules, dn->skipped, dn->gen, dn->alive});
            g_bytes_unref(bytes);
            return 0;
        }, done);
    }).detach();
}

void wipe_json_secrets(passkeys::Json& j) {
    Vault::wipe(j.string);
    for (auto& i : j.items) wipe_json_secrets(i);
    for (auto& m : j.members) wipe_json_secrets(m.second);
}

// Set around the reader started by a stored per-site choice: no CSS fallback (a page without an article stays as it is).
bool g_reader_auto = false;

// ==================== PER-SITE SETTINGS APPLIED TO A VIEW (user agent, pop-ups, autoplay, camera and microphone) ====================
// Called before a navigation commits (typed address, link, back/forward) and again at commit. Isolated and Tor tabs never
// read the stored site preferences: they always get the browser defaults.
std::string site_ua_for(const std::string& url, bool private_tab) {
    if (private_tab || !is_web_uri(url)) return std::string();
    return g_site_prefs.user_agent(SitePrefs::host_of(url));
}

// [fix] item 3: Settings -> smallest text size (set by apply_media_settings); applied here per page, to web pages only.
int g_min_font_px = 0;
void apply_site_view_settings(WebKitWebView* view, const std::string& url, bool isolated, bool tor, const std::string& default_ua,
                              bool global_allow_popups) {
    if (!view) return;
    WebKitSettings* st = webkit_web_view_get_settings(view);
    if (!st) return;
    const bool web = is_web_uri(url);
    webkit_settings_set_minimum_font_size(st, ui_fix::min_font_for_page(web, g_min_font_px));
    const bool use_prefs = web && !isolated && !tor;
    const std::string host = use_prefs ? SitePrefs::host_of(url) : std::string();
    const std::string ua = use_prefs ? g_site_prefs.user_agent(host) : std::string();
    webkit_settings_set_user_agent(st, (ua.empty() ? default_ua : ua).c_str());
    Perm popups = host.empty() ? Perm::Ask : g_site_prefs.permission(host, "popups");
    webkit_settings_set_javascript_can_open_windows_automatically(
        st, popups == Perm::Allow ? 1 : popups == Perm::Block ? 0 : (global_allow_popups ? 1 : 0));
    // Autoplay is allowed everywhere by default; a site set to Block needs a click first.
    const bool autoplay_blocked = !host.empty() && g_site_prefs.permission(host, "autoplay") == Perm::Block;
    webkit_settings_set_media_playback_requires_user_gesture(st, autoplay_blocked ? 1 : 0);
    // Camera and microphone: a web page can ask only while the view allows media streams (a goudp:// page is handled
    // elsewhere and left alone). Never over Tor, never when the site is blocked for both.
    if (!is_goudp_url(url)) {
        const bool blocked = !host.empty() && g_site_prefs.permission(host, "camera") == Perm::Block &&
                             g_site_prefs.permission(host, "microphone") == Perm::Block;
        set_media_stream(view, web && !tor && !blocked);
    }
}

// ==================== SITE PERMISSION PROMPTS (camera, microphone, location, notifications) ====================
// One bar at a time under the site-mode bar; further requests wait their turn. A dismissed bar, a navigation away
// or a closed tab denies. Nothing is ever allowed without the stored choice of the user or a click on Allow.
struct PermPending {
    gpointer request = nullptr;           // our own reference
    WebKitWebView* view = nullptr;
    std::string host;
    std::vector<std::string> kinds;       // site_prefs kinds to remember
    std::string what;                     // "use your camera" (verb phrase after "wants to")
    bool can_remember = false;
};
std::deque<PermPending> g_perm_queue;
// [fix3] 3: a click on Allow WITHOUT "remember" (and every Allow in an isolated tab) is not stored in the site settings, but the page
// was told "granted". Its notifications must still show for this page: (view, host) pairs allowed for the current document.
// Dropped when the view commits another page or goes away (perm_drop_view).
std::set<std::pair<WebKitWebView*, std::string>> g_notif_session_allow;
std::set<std::pair<std::string, std::string>> g_perm_default_named;  // (host, kind) already announced as refused; memory only
GtkWidget* g_perm_bar = nullptr;
GtkWidget* g_perm_lbl = nullptr;
GtkWidget* g_perm_remember = nullptr;

void perm_call(const char* fn, gpointer request) {
    using Fn = void (*)(gpointer);
    const auto f = reinterpret_cast<Fn>(dlsym(RTLD_DEFAULT, fn));
    if (f) f(request);
}

void perm_show_front() {
    if (!g_perm_bar) return;
    if (g_perm_queue.empty()) { gtk_widget_hide(g_perm_bar); return; }
    const PermPending& p = g_perm_queue.front();
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_perm_lbl), (p.host + " wants to " + p.what).c_str());  // [fix5] 2: `what` is a verb phrase
    gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(g_perm_remember), 0);
    gtk_widget_set_no_show_all(g_perm_bar, 0);
    gtk_widget_show_all(g_perm_bar);
    gtk_widget_set_no_show_all(g_perm_bar, 1);
    if (!p.can_remember) gtk_widget_hide(g_perm_remember);
}

// Answers the request on the bar. remember stores the choice for the site (only when the checkbox is ticked and allowed).
void perm_answer_front(bool allow) {
    if (g_perm_queue.empty()) return;
    PermPending p = std::move(g_perm_queue.front());
    g_perm_queue.pop_front();
    if (allow && std::find(p.kinds.begin(), p.kinds.end(), "notifications") != p.kinds.end())
        g_notif_session_allow.insert({p.view, p.host});  // [fix3] 3
    if (allow && p.can_remember && g_perm_remember && gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_perm_remember))) {
        for (const auto& k : p.kinds) g_site_prefs.set_permission(p.host, k, Perm::Allow);
        site_prefs_save();
    } else if (!allow && p.can_remember && g_perm_remember && gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_perm_remember))) {
        for (const auto& k : p.kinds) g_site_prefs.set_permission(p.host, k, Perm::Block);
        site_prefs_save();
    }
    perm_call(allow ? "webkit_permission_request_allow" : "webkit_permission_request_deny", p.request);
    g_object_unref(p.request);
    perm_show_front();
}

// Denies everything still waiting for this view (page navigated away, tab closed or rebuilt).
void perm_drop_view(WebKitWebView* view) {
    for (auto it = g_notif_session_allow.begin(); it != g_notif_session_allow.end();)  // [fix3] 3
        it = it->first == view ? g_notif_session_allow.erase(it) : std::next(it);
    if (g_perm_queue.empty()) return;
    const bool front_was = g_perm_queue.front().view == view;
    for (auto it = g_perm_queue.begin(); it != g_perm_queue.end();) {
        if (it->view == view) {
            perm_call("webkit_permission_request_deny", it->request);
            g_object_unref(it->request);
            it = g_perm_queue.erase(it);
        } else {
            ++it;
        }
    }
    if (front_was) perm_show_front();
}

// Builds the bar once (same widget names as the site-mode bar, so it looks the same) and puts it under that bar.
void perm_ensure_bar(GtkWidget* root_box, GtkWidget* after) {
    if (g_perm_bar || !root_box) return;
    g_perm_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(g_perm_bar, "site-bar");
    g_perm_lbl = gtk_label_new("");
    gtk_widget_set_name(g_perm_lbl, "site-bar-lbl");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(g_perm_lbl), 0.0f);
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(g_perm_lbl), 3);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(g_perm_bar), g_perm_lbl, 1, 1, 0);
    for (const bool allow : {true, false}) {
        GtkWidget* b = gtk_button_new_with_label(allow ? "Allow" : "Block");
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            perm_answer_front(d != nullptr);
        }), allow ? reinterpret_cast<gpointer>(1) : nullptr, nullptr, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(g_perm_bar), b, 0, 0, 0);
    }
    g_perm_remember = gtk_check_button_new_with_label("Remember for this site");
    gtk_widget_set_name(g_perm_remember, "site-bar-noask");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(g_perm_bar), g_perm_remember, 0, 0, 0);
    GtkWidget* x = gtk_button_new_with_label("x");
    gtk_style_context_add_class(gtk_widget_get_style_context(x), "plain-btn");
    gtk_widget_set_tooltip_text(x, "Dismiss (blocks this time)");
    g_signal_connect_data(x, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer) {
        // Dismissed = denied this time; nothing is remembered.
        if (g_perm_remember) gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(g_perm_remember), 0);
        perm_answer_front(false);
    }), nullptr, nullptr, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(g_perm_bar), x, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box), g_perm_bar, 0, 1, 0);
    // right below the site-mode bar
    gint pos = 0, i = 0;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(root_box));
    for (GList* it = kids; it; it = it->next, ++i) if (it->data == after) pos = i + 1;
    g_list_free(kids);
    gtk_box_reorder_child(reinterpret_cast<GtkBox*>(root_box), g_perm_bar, pos);
    gtk_widget_set_no_show_all(g_perm_bar, 1);
    gtk_widget_hide(g_perm_bar);
}

// Writes a file readable by the owner only (0600 from the first byte, an existing file is cut and set to 0600, symlinks refused).
bool write_private_file(const std::string& path, const std::string& data) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    bool ok = ::fchmod(fd, 0600) == 0;
    size_t off = 0;
    while (ok && off < data.size()) {
        const ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        if (n <= 0) ok = false; else off += static_cast<size_t>(n);
    }
    return (::close(fd) == 0) && ok;
}

// A save or open dialog; "" when cancelled. `html_filter` limits the open dialog to .html/.htm files.
std::string choose_file_path(GtkWidget* window, const char* title, bool save, const std::string& suggested, bool html_filter) {
    GtkFileChooserNative* dlg = gtk_file_chooser_native_new(title, reinterpret_cast<GtkWindow*>(window), save ? 1 : 0, save ? "_Save" : "_Open", "_Cancel");
    auto* chooser = reinterpret_cast<GtkFileChooser*>(dlg);
    if (save) {
        gtk_file_chooser_set_do_overwrite_confirmation(chooser, 1);
        gtk_file_chooser_set_current_name(chooser, suggested.c_str());
    } else if (html_filter) {
        GtkFileFilter* filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, "Bookmark files (*.html)");
        gtk_file_filter_add_pattern(filter, "*.[hH][tT][mM][lL]");
        gtk_file_filter_add_pattern(filter, "*.[hH][tT][mM]");
        gtk_file_chooser_add_filter(chooser, filter);
    }
    std::string picked;
    if (gtk_native_dialog_run(reinterpret_cast<GtkNativeDialog*>(dlg)) == -3 /* GTK_RESPONSE_ACCEPT */) {
        if (gchar* n = gtk_file_chooser_get_filename(chooser)) { picked = n; g_free(n); }
    }
    g_object_unref(dlg);
    return picked;
}

// Runs a program with a fixed argument list (no shell) and returns its standard output, at most `cap` bytes; false when it
// could not start, did not finish in `timeout_ms` or failed.
bool run_capture(const std::vector<std::string>& args, std::string& out, int timeout_ms, size_t cap = 4096) {
    out.clear();
    if (args.empty()) return false;
    int fds[2];
    if (::pipe2(fds, O_CLOEXEC) != 0) return false;
    const pid_t pid = ::fork();
    if (pid < 0) { ::close(fds[0]); ::close(fds[1]); return false; }
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) { ::dup2(devnull, 0); ::dup2(devnull, 2); }
        ::dup2(fds[1], 1);
        std::vector<char*> argv;
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    ::close(fds[1]);
    const gint64 deadline = g_get_monotonic_time() + static_cast<gint64>(timeout_ms) * 1000;
    ::fcntl(fds[0], F_SETFL, ::fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    int status = 0;
    bool done = false;
    char buf[512];
    while (g_get_monotonic_time() < deadline) {
        const ssize_t n = ::read(fds[0], buf, sizeof(buf));
        if (n > 0 && out.size() < cap) out.append(buf, static_cast<size_t>(n));
        if (::waitpid(pid, &status, WNOHANG) == pid) { done = true; break; }
        if (n <= 0) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (!done) { ::kill(pid, SIGKILL); ::waitpid(pid, &status, 0); }
    else for (ssize_t n; (n = ::read(fds[0], buf, sizeof(buf))) > 0 && out.size() < cap;) out.append(buf, static_cast<size_t>(n));
    ::close(fds[0]);
    return done && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// The desktop file of this installation ("" when none is installed): the system launcher entry, or a user entry whose
// Exec line starts with this very program.
std::string installed_desktop_id() {
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    const std::string self = n > 0 ? std::string(buf, static_cast<size_t>(n)) : std::string();
    std::vector<std::string> dirs = {"/usr/local/share/applications", "/usr/share/applications"};
    if (const char* home = std::getenv("HOME"); home && *home) dirs.insert(dirs.begin(), std::string(home) + "/.local/share/applications");
    for (const char* id : {"perow-experimental.desktop", "perow.desktop", "horeyeus-base.desktop"}) {
        for (const auto& d : dirs) {
            std::ifstream in(d + "/" + id);
            if (!in) continue;
            std::string line, exec;
            for (int i = 0; i < 80 && std::getline(in, line); ++i)
                if (line.rfind("Exec=", 0) == 0) { exec = line.substr(5); break; }
            const std::string first = exec.substr(0, exec.find(' '));
            const std::string name = id;
            if (name == "perow.desktop" ? first == "perow-launcher"
                : name == "horeyeus-base.desktop" ? first == "horeyeus-launcher" : (!self.empty() && first == self)) return id;
        }
    }
    return "";
}

// Removes an offline reading copy, only when it is a regular .mhtml file directly inside the offline folder.
void delete_offline_copy(const std::string& dir, const std::string& path) {
    if (path.empty() || dir.empty()) return;
    std::error_code ec;
    const fs::path p = fs::path(path).lexically_normal();
    if (p.parent_path() != fs::path(dir).lexically_normal() || p.extension() != ".mhtml") return;
    if (fs::is_regular_file(fs::symlink_status(p, ec)) && !ec) fs::remove(p, ec);
}

// One question with Add / Cancel under the site-mode bar (same look as the permission bar). Used by "Add search keyword".
GtkWidget* g_ask_bar = nullptr;
GtkWidget* g_ask_lbl = nullptr;
std::function<void()> g_ask_yes;
void ask_bar_hide() {
    g_ask_yes = nullptr;
    if (g_ask_bar) gtk_widget_hide(g_ask_bar);
}
void ask_bar_show(GtkWidget* root_box, GtkWidget* after, const std::string& text, const char* yes_label, std::function<void()> yes) {
    if (!root_box) return;
    if (!g_ask_bar) {
        g_ask_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_set_name(g_ask_bar, "site-bar");
        g_ask_lbl = gtk_label_new("");
        gtk_widget_set_name(g_ask_lbl, "site-bar-lbl");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(g_ask_lbl), 0.0f);
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(g_ask_lbl), 3);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(g_ask_bar), g_ask_lbl, 1, 1, 0);
        for (const bool yes_btn : {true, false}) {
            GtkWidget* b = gtk_button_new_with_label(yes_btn ? yes_label : "Cancel");
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
            g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                if (!app_alive_flag() || !app_alive_flag()->load()) return;
                std::function<void()> go = d ? g_ask_yes : nullptr;
                ask_bar_hide();
                if (go) go();
            }), yes_btn ? reinterpret_cast<gpointer>(1) : nullptr, nullptr, 0);
            gtk_box_pack_start(reinterpret_cast<GtkBox*>(g_ask_bar), b, 0, 0, 0);
            if (yes_btn) g_object_set_data(reinterpret_cast<GObject*>(g_ask_bar), "yes-btn", b);
        }
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box), g_ask_bar, 0, 1, 0);
        gint pos = 0, i = 0;
        GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(root_box));
        for (GList* it = kids; it; it = it->next, ++i) if (it->data == after) pos = i + 1;
        g_list_free(kids);
        gtk_box_reorder_child(reinterpret_cast<GtkBox*>(root_box), g_ask_bar, pos);
        gtk_widget_set_no_show_all(g_ask_bar, 1);
    }
    if (GtkWidget* yb = static_cast<GtkWidget*>(g_object_get_data(reinterpret_cast<GObject*>(g_ask_bar), "yes-btn")))
        gtk_button_set_label(reinterpret_cast<GtkButton*>(yb), yes_label);
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_ask_lbl), text.c_str());
    g_ask_yes = std::move(yes);
    gtk_widget_set_no_show_all(g_ask_bar, 0);
    gtk_widget_show_all(g_ask_bar);
    gtk_widget_set_no_show_all(g_ask_bar, 1);
}

// [sugg] B93/B63/B83/B86: state of the address-bar suggestion wiring (there is one address bar per process).
struct SuggState {
    std::string prev_text;            // entry text before the change being handled
    bool setting = false;             // true while we insert an inline completion ourselves
    std::string completed_full;       // entry text right after a completion ("" = none)
    size_t completed_typed_chars = 0; // characters of it the user typed
    unsigned long long idle_gen = 0;  // newest scheduled completion; older ones are dropped
    std::vector<bool> switch_rows;    // per row of the list now shown: "Switch to tab"
    std::string last_raw, last_url;   // last typed address and what it became (error page search link)
    long long last_at = 0;
    bool intranet_bar_shown = false;  // the ask bar now shows our "Did you mean" question
};
SuggState g_sugg;
// What the user typed in the address bar: the entry text without a still-selected inline completion.
std::string sugg_typed_text(GtkWidget* entry) {
    const gchar* txt = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(entry));
    std::string now = txt ? txt : "";
    if (!g_sugg.completed_full.empty() && now == g_sugg.completed_full) {
        gint st = 0, en = 0;
        if (gtk_editable_get_selection_bounds(reinterpret_cast<GtkEditable*>(entry), &st, &en) &&
            static_cast<size_t>(st) == g_sugg.completed_typed_chars && static_cast<size_t>(en) == sugg_codepoints(now)) {
            size_t bytes = 0, chars = 0;
            while (bytes < now.size() && chars < g_sugg.completed_typed_chars) {
                ++bytes;
                while (bytes < now.size() && (static_cast<unsigned char>(now[bytes]) & 0xC0) == 0x80) ++bytes;
                ++chars;
            }
            now.resize(bytes);
        }
    }
    return now;
}

// Short keyword for a search address: the name part of the host ("search.brave.com" -> "brave"), lower case, letters, digits
// and '-', at most 12, made unique among the existing keys.
std::string keyword_key_for_host(const std::string& host, const std::vector<SearchKeyword>& existing) {
    std::vector<std::string> labels;
    std::string cur;
    for (char c : host) { if (c == '.') { labels.push_back(cur); cur.clear(); } else cur.push_back(c); }
    labels.push_back(cur);
    std::string base = labels.size() >= 2 ? labels[labels.size() - 2] : labels[0];
    if (labels.size() >= 3 && labels.back().size() == 2 && base.size() <= 3) base = labels[labels.size() - 3];
    std::string key;
    for (char c : base) {
        const char l = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '-') key.push_back(l);
    }
    if (key.size() > 12) key.resize(12);
    if (key.empty()) key = "site";
    auto taken = [&](const std::string& k) { for (const auto& e : existing) if (e.key == k) return true; return false; };
    std::string out = key;
    for (int n = 2; taken(out) && n < 100; ++n) out = key + std::to_string(n);
    return taken(out) ? std::string() : out;
}

} // namespace

// ==================== APP LIFECYCLE, PROXY, JS POLICY AND THEME CSS ====================
BrowserApp::BrowserApp(PrivacyManager& privacy,
                       BookmarkManager& bookmarks,
                       UserConfig& config)
    : privacy_(privacy), bookmarks_(bookmarks), config_(config) {
    config_.bridge_token = UserConfig::new_bridge_token();
    reading_.init(bookmarks_.storage_dir());
    active_tor_proxy_uri_ = "socks5://127.0.0.1:" + std::to_string(config_.tor_socks_port);
    account_ = load_account_session(UserConfig::data_root_dir());
    app_alive_flag() = std::make_shared<std::atomic<bool>>(true);
    // Icons are kept only for sites that still have a bookmark.
    std::set<std::string> keep;
    for (const auto& b : bookmarks_.page_bookmarks()) keep.insert(favicon_cache::host_of(b.url));
    favicon_cache::prune(bookmark_icon_root(), keep);
}

BrowserApp::~BrowserApp() {
    g_downloads_push = nullptr;
    g_filter_loaded = nullptr;
    ++g_filter_generation;
    if (app_alive_flag()) app_alive_flag()->store(false);
    passkeys_.reset();  // cancels open passkey ceremonies and joins their worker threads
    ai_bridge_.reset();
    ai_.reset();        // joins the AI worker, download and reaper threads before the secret store goes
    privacy_.shutdown_and_delete_cache();
    if (toast_source_id_) g_source_remove(toast_source_id_);
    if (shutdown_timer_id_) g_source_remove(shutdown_timer_id_);
    for (auto& t : tabs_) release_tab_context(t.get());
    if (ai_panel_tab_) {  // its widgets go with the window; only the web context pieces are ours
        release_tab_context(ai_panel_tab_.get());
        ai_panel_tab_.reset();
    }
    tor_.stop_managed_tor();
    for (const auto& t : tabs_) go_udp_stop(t->udp, t->isolated);
    if (css_provider_) { g_object_unref(css_provider_); css_provider_ = nullptr; }
    local_chatd_stop(local_chatd_);
    if (ucm_) { g_object_unref(ucm_); ucm_ = nullptr; }
    if (web_ctx_) { g_object_unref(web_ctx_); web_ctx_ = nullptr; }
    if (wdm_) { g_object_unref(wdm_); wdm_ = nullptr; }
}

void BrowserApp::release_tab_context(BrowserTab* tab) {
    if (!tab) return;
    if (tab->web_view) perm_drop_view(tab->web_view);  // nothing may answer a prompt of a view that is going away
    if (tab->content_manager) { g_object_unref(tab->content_manager); tab->content_manager = nullptr; }
    if (tab->own_ctx) { g_object_unref(tab->own_ctx); tab->own_ctx = nullptr; }
    if (tab->own_wdm) { g_object_unref(tab->own_wdm); tab->own_wdm = nullptr; }
}

void BrowserApp::apply_tor_proxy_to_wdm(WebKitWebsiteDataManager* wdm, bool enable, const std::string& proxy_uri) {
    if (!wdm) return;
    if (enable) {
        const gchar* ignore_hosts[] = {nullptr};
        WebKitNetworkProxySettings* ps = webkit_network_proxy_settings_new(proxy_uri.c_str(), ignore_hosts);
        webkit_website_data_manager_set_network_proxy_settings(wdm, WEBKIT_NETWORK_PROXY_MODE_CUSTOM, ps);
        webkit_network_proxy_settings_free(ps);
    } else {
        webkit_website_data_manager_set_network_proxy_settings(wdm, WEBKIT_NETWORK_PROXY_MODE_NO_PROXY, nullptr);
    }
}

void BrowserApp::apply_js_policy_for_tab(BrowserTab* tab) {
    if (!tab || !tab->web_view) return;
    WebKitSettings* settings = webkit_web_view_get_settings(tab->web_view);
    if (!settings) return;
    bool is_internal = (tab->uri.rfind("perow://", 0) == 0);
    bool allow_js = is_internal || !config_.js_blocker_enabled;
    webkit_settings_set_enable_javascript(settings, 1);
    webkit_settings_set_enable_javascript_markup(settings, allow_js ? 1 : 0);
}

void BrowserApp::apply_theme_css() {
    GdkScreen* screen = gdk_screen_get_default();
    if (css_provider_ && screen) {
        gtk_style_context_remove_provider_for_screen(screen, reinterpret_cast<GtkStyleProvider*>(css_provider_));
        g_object_unref(css_provider_);
        css_provider_ = nullptr;
    }
    css_provider_ = gtk_css_provider_new();
    std::string css = build_theme_css(config_);
    GError* err = nullptr;
    gtk_css_provider_load_from_data(css_provider_, css.c_str(), -1, &err);
    if (err) {
        std::cerr << "[CSS warning] " << (err->message ? err->message : "") << "\n";
        g_error_free(err);
    }
    if (screen) {
        gtk_style_context_add_provider_for_screen(
            screen, reinterpret_cast<GtkStyleProvider*>(css_provider_), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    for (const auto& t : tabs_) update_tab_icon(t.get());  // the interface size may have changed
    rebuild_bookmarks_bar();                                // so may the size of the bookmark icons
}

// ==================== BETA LAYOUT AND TOOLBAR ARRANGEMENT ====================
namespace {

// Moves `w` into GtkBox `box` (keeping it alive across the reparent) and sets its packing.
// position < 0 appends; force re-appends even when `w` already lives in `box`.
void beta_move_into_box(GtkWidget* w, GtkWidget* box, gint position, bool expand, guint padding, bool force = false) {
    if (!w || !box) return;
    GtkWidget* parent = gtk_widget_get_parent(w);
    if (parent != box || force) {
        g_object_ref(w);
        if (parent) gtk_container_remove(reinterpret_cast<GtkContainer*>(parent), w);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), w, expand ? 1 : 0, expand ? 1 : 0, padding);
        g_object_unref(w);
    } else {
        gtk_box_set_child_packing(reinterpret_cast<GtkBox*>(box), w, expand ? 1 : 0, expand ? 1 : 0, padding, 0 /* GTK_PACK_START */);
    }
    if (position >= 0) gtk_box_reorder_child(reinterpret_cast<GtkBox*>(box), w, position);
}

std::string ascii_upper(std::string s) {
    for (char& ch : s) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x80) ch = static_cast<char>(std::toupper(u));
    }
    return s;
}

}  // namespace

int BrowserApp::tab_label_chars() const {
    return chrome::title_chars(chrome::place_of(config_.beta.get(beta::kTabPosition)));
}

// Horizontal strips: the title asks for almost nothing and fills the width fit_tabs_to_window() gives the tab,
// so a tab does not grow or shrink with its title. Vertical tabs take the column width instead.
void BrowserApp::size_tab_label(BrowserTab* tab) {
    if (!tab || !tab->tab_label) return;
    const bool vertical = config_.beta.get(beta::kTabPosition) == "left";
    auto* label = reinterpret_cast<GtkLabel*>(tab->tab_label);
    gtk_label_set_max_width_chars(label, vertical ? tab_label_chars() : 1);
    gtk_label_set_width_chars(label, vertical ? -1 : 1);
}

void BrowserApp::fit_tabs_to_window() {
    if (!window_ || !tab_bar_ || !tab_scroll_ || !tab_row_ || !new_tab_btn_ || tabs_.empty()) return;
    if (tab_drag_.active) return;  // a drag works with the sizes it measured; tab_drag_end() refits
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    auto px = [sc](int base) { return static_cast<int>(std::lround(base * sc)); };
    const chrome::Place place = chrome::place_of(config_.beta.get(beta::kTabPosition));
    const bool vertical = place == chrome::Place::Left;
    const std::string& close = config_.tab_close_button;

    GtkStyleContext* bar = gtk_widget_get_style_context(tab_bar_);
    auto set_class = [bar](const char* cls, bool on) {
        if (on) gtk_style_context_add_class(bar, cls); else gtk_style_context_remove_class(bar, cls);
    };
    set_class("tabs-close-always", close == "always");

    chrome::TabFit fit;
    int speakers = 0, speaker_extra = 0;
    // Pinned tabs have a fixed small width and are left out of the width share.
    size_t n_pinned = 0;
    for (const auto& t : tabs_) if (t->pinned) ++n_pinned;
    const int pinned_w = px(chrome::kPinnedTabW);
    const bool active_pinned = current_tab_ && current_tab_->pinned;
    if (!vertical) {
        int avail = gtk_widget_get_allocated_width(tab_scroll_);
        if (place == chrome::Place::Inline) {
            // The strip here is as wide as its tabs, so its own width cannot be the measure: take a share of the window.
            // What the toolbar has left once every other control has its smallest width.
            GtkWidget* bar_w = home_bar_scroll_ ? home_bar_scroll_ : window_;
            int room = gtk_widget_get_allocated_width(bar_w) - px(24);
            if (home_bar_ && gtk_widget_get_parent(tab_bar_) == home_bar_) {
                GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(home_bar_));
                for (GList* k = kids; k; k = k->next) {
                    auto* w = static_cast<GtkWidget*>(k->data);
                    if (w == tab_bar_ || !gtk_widget_get_visible(w)) continue;
                    gint min_w = 0, nat_w = 0;
                    gtk_widget_get_preferred_width(w, &min_w, &nat_w);
                    room -= min_w + 5 + 4;  // box spacing and the child's own packing
                }
                g_list_free(kids);
            } else {
                room = room * 28 / 100;
            }
            avail = gtk_widget_get_allocated_width(bar_w) > 1 ? std::clamp(room, px(140), px(560)) : 0;
        }
        if (avail <= 1) return;  // not laid out yet; the first size-allocate comes back here
        const int strip_w = avail;
        if (gtk_widget_get_parent(new_tab_btn_) == tab_row_)  // the + button, its padding and the box spacing
            avail -= std::max(px(36), static_cast<int>(gtk_widget_get_allocated_width(new_tab_btn_))) + 6;
        if (auto* sb = static_cast<GtkWidget*>(g_object_get_data(tab_row_, "tab-search-btn")))  // [fix] item 8: the tab search button
            if (gtk_widget_get_parent(sb) == tab_row_ && gtk_widget_get_visible(sb))
                avail -= std::max(px(36), static_cast<int>(gtk_widget_get_allocated_width(sb))) + 6;
        const chrome::Metrics m = chrome::metrics(config_.beta.get(beta::kDensity), place);
        const int smallest = px(chrome::tab_min_width(config_.tab_min_size, m));
        const int active_min = active_pinned ? 0 : px(120);  // a pinned active tab needs no extra room from the others
        fit = chrome::tab_fit_pinned(tabs_.size(), n_pinned, avail, 2, pinned_w, smallest, px(m.tab_max), active_min);
        // A speaker button does not fit on a very small tab: such a tab gets extra room, taken evenly from the others.
        for (const auto& t : tabs_)
            if (!t->pinned && t.get() != current_tab_ && t->mute_btn && gtk_widget_get_visible(t->mute_btn)) ++speakers;
        if (speakers > 0 && fit.tab < px(72)) {
            speaker_extra = px(22);
            fit = chrome::tab_fit_pinned(tabs_.size(), n_pinned, avail - speakers * speaker_extra, 2, pinned_w, smallest, px(m.tab_max),
                                         active_min);
            if (fit.tab >= px(72)) speaker_extra = 0;
        }
        // In the toolbar the strip asks for exactly the room its tabs need (at most its share), so the address bar
        // cannot squeeze it into scrolling while the tabs could still be seen.
        auto* sw = reinterpret_cast<GtkScrolledWindow*>(tab_scroll_);
        int need = -1;
        if (place == chrome::Place::Inline) {
            const int count = static_cast<int>(tabs_.size() - n_pinned);
            const int unpinned_w = count == 0 ? 0 : active_pinned ? count * (fit.tab + 2) : fit.active + (count - 1) * (fit.tab + 2);
            need = std::min(strip_w, (strip_w - avail) + static_cast<int>(n_pinned) * (pinned_w + 2) + unpinned_w + speakers * speaker_extra);
        }
        if (need != inline_strip_w_) {
            inline_strip_w_ = need;
            gtk_scrolled_window_set_min_content_width(sw, -1);
            if (need > 0) gtk_scrolled_window_set_max_content_width(sw, strip_w);
            gtk_scrolled_window_set_min_content_width(sw, need);
        }
    }
    set_class("tabs-tight", !vertical && fit.tab < px(72));

    const bool only_active = close == "active" || (!vertical && fit.tab < px(112));
    for (const auto& t : tabs_) {
        if (!t->tab_box || !t->tab_row || !t->close_btn) continue;
        const bool active = t.get() == current_tab_;
        if (t->pinned) {
            // Pinned: no close button. Horizontal strip: only the website icon (no title, no speaker), fixed width.
            // Side strip: the title stays and the pin marker shows.
            gtk_widget_hide(t->close_btn);
            if (t->pin_icon) gtk_widget_set_visible(t->pin_icon, vertical);
            if (vertical) {
                gtk_widget_show(t->tab_label);
                gtk_widget_set_halign(t->tab_title_box, GTK_ALIGN_FILL);
                gint cur_w = -1, cur_h = -1;
                gtk_widget_get_size_request(t->tab_row, &cur_w, &cur_h);
                if (cur_w != -1) gtk_widget_set_size_request(t->tab_row, -1, -1);
            } else {
                gtk_widget_hide(t->tab_label);
                if (t->mute_btn) gtk_widget_hide(t->mute_btn);
                gtk_widget_set_halign(t->tab_title_box, GTK_ALIGN_CENTER);
                GtkStyleContext* ctx = gtk_widget_get_style_context(t->tab_box);
                const guint state = gtk_style_context_get_state(ctx);
                GtkBorder margin{0, 0, 0, 0}, border{0, 0, 0, 0}, padding{0, 0, 0, 0};
                gtk_style_context_get_margin(ctx, state, &margin);
                gtk_style_context_get_border(ctx, state, &border);
                gtk_style_context_get_padding(ctx, state, &padding);
                const int pw = std::max(1, pinned_w - margin.left - margin.right - border.left - border.right - padding.left - padding.right);
                gint cur_w = -1, cur_h = -1;
                gtk_widget_get_size_request(t->tab_row, &cur_w, &cur_h);
                if (cur_w != pw) gtk_widget_set_size_request(t->tab_row, pw, -1);
            }
            continue;
        }
        if (t->pin_icon) gtk_widget_hide(t->pin_icon);
        if (active || !only_active) gtk_widget_show(t->close_btn);
        else gtk_widget_hide(t->close_btn);
        // Too narrow for a few letters next to the speaker and close button: only the website icon stays, centred.
        const int buttons = (t->mute_btn && gtk_widget_get_visible(t->mute_btn) ? px(24) : 0) + (active || !only_active ? px(44) : 0);
        // 68 is what an inactive tab has left when its close button first appears (112 - 44), so the title stays then.
        const bool show_title = vertical || (active ? fit.active : fit.tab) - buttons >= px(active ? 72 : 68);
        if (show_title) gtk_widget_show(t->tab_label); else gtk_widget_hide(t->tab_label);
        gtk_widget_set_halign(t->tab_title_box, show_title ? GTK_ALIGN_FILL : GTK_ALIGN_CENTER);
        int want = -1;
        if (!vertical) {
            GtkStyleContext* ctx = gtk_widget_get_style_context(t->tab_box);
            const guint state = gtk_style_context_get_state(ctx);
            GtkBorder margin{0, 0, 0, 0}, border{0, 0, 0, 0}, padding{0, 0, 0, 0};
            gtk_style_context_get_margin(ctx, state, &margin);
            gtk_style_context_get_border(ctx, state, &border);
            gtk_style_context_get_padding(ctx, state, &padding);
            const bool speaker = !active && t->mute_btn && gtk_widget_get_visible(t->mute_btn);
            want = std::max(1, (active ? fit.active : fit.tab) + (speaker ? speaker_extra : 0) - margin.left - margin.right - border.left - border.right -
                                   padding.left - padding.right);
        }
        gint cur_w = -1, cur_h = -1;
        gtk_widget_get_size_request(t->tab_row, &cur_w, &cur_h);
        if (cur_w != want) gtk_widget_set_size_request(t->tab_row, want, -1);
    }
}

void BrowserApp::apply_beta_layout() {
    if (!window_ || !root_box_ || !tab_bar_ || !home_bar_ || !content_row_ || !tab_scroll_ || !tab_row_) return;
    // The Original widget tree from build_window() is never touched until a reskin (or
    // HOREYEUS_DEV=1) is used; after that the engine also restores the Original arrangement.
    if (!beta::dev_enabled() && !config_.beta.active() && !beta_layout_touched_) { fit_tabs_to_window(); return; }
    beta_layout_touched_ = true;

    const std::string pos = config_.beta.get(beta::kTabPosition);
    const std::string newtab = config_.beta.get(beta::kNewTabButton);
    const std::string toolbar = config_.beta.get(beta::kToolbar);
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);

    // ==================== TAB PLACEMENT ====================
    GtkStyleContext* tsc = gtk_widget_get_style_context(tab_bar_);
    for (const char* cls : {"tabs-top", "tabs-bottom", "tabs-left", "tabs-inline"}) gtk_style_context_remove_class(tsc, cls);
    gtk_style_context_add_class(tsc, ("tabs-" + pos).c_str());

    const bool vertical = (pos == "left");
    const GtkOrientation orient = vertical ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL;
    gtk_orientable_set_orientation(reinterpret_cast<GtkOrientable*>(tab_bar_), orient);
    gtk_orientable_set_orientation(reinterpret_cast<GtkOrientable*>(tab_row_), orient);
    gtk_orientable_set_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_), orient);
    auto* sw = reinterpret_cast<GtkScrolledWindow*>(tab_scroll_);
    gtk_scrolled_window_set_policy(sw, vertical ? GTK_POLICY_NEVER : GTK_POLICY_AUTOMATIC,
                                   vertical ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER);
    // Inline tabs size to their content (capped) so the address bar keeps the remaining width.
    gtk_scrolled_window_set_propagate_natural_width(sw, pos == "inline" ? 1 : 0);
    gtk_scrolled_window_set_max_content_width(sw, pos == "inline" ? static_cast<gint>(std::lround(560 * sc)) : -1);
    gtk_widget_set_size_request(tab_bar_, vertical ? static_cast<gint>(std::lround(220 * sc)) : -1, -1);

    if (pos == "top") {
        beta_move_into_box(tab_bar_, root_box_, 0, false, 0);
    } else if (pos == "bottom") {
        // Appending a pack-start child puts it right under the page area and above the
        // pack-end find / toast / command bars.
        beta_move_into_box(tab_bar_, root_box_, -1, false, 0, true);
    } else if (pos == "left") {
        beta_move_into_box(tab_bar_, content_row_, 0, false, 0);
    }  // "inline" is placed by arrange_toolbar() between the nav buttons and the address bar.
    // The window-button row always stays the first row, above the tabs.
    if (win_row_) gtk_box_reorder_child(reinterpret_cast<GtkBox*>(root_box_), win_row_, 0);

    // ==================== NEW-TAB BUTTON ====================
    if (newtab == "start") beta_move_into_box(new_tab_btn_, tab_row_, 0, false, 2);
    else if (newtab == "end") beta_move_into_box(new_tab_btn_, tab_row_, 1, false, 2);
    if (auto* cap = static_cast<GtkWidget*>(g_object_get_data(new_tab_btn_, "caption"))) {
        if (vertical && newtab != "toolbar") gtk_widget_show(cap);
        else gtk_widget_hide(cap);
    }

    // ==================== TOOLBAR ARRANGEMENT ====================
    // Also hosts inline tabs and the toolbar "+" button.
    arrange_toolbar(toolbar, pos, newtab);

    // ==================== TAB LABELS ====================
    // Width and bracket caps.
    for (const auto& t : tabs_) {
        size_tab_label(t.get());
        update_tab_label(t.get());
    }
    apply_bookmarks_bar();  // the tab strip may have moved: the bookmarks bar stays right under the toolbar
    fit_tabs_to_window();
}

// Buttons the current window width has no room for, least used first. Settings, ⋮, back, reload and
// the address bar always stay. The rank is the fit tier from which a button is hidden (0 = never).
int BrowserApp::homebar_fit_rank(GtkWidget* w) const {
    if (!w) return 0;
    if (w == share_btn_ || w == sec_w(sec_badge_)) return 1;
    if (w == forward_btn_ || w == downloads_btn_ || w == cmd_toggle_btn_ || w == passwords_btn_ || w == ai_btn_) return 2;
    if (w == home_btn_ || w == bookmark_btn_ || w == privacy_btn_ || w == extensions_btn_) return 3;
    return 0;
}

std::vector<GtkWidget*> BrowserApp::homebar_fit_hidden() const {
    std::vector<GtkWidget*> out;
    for (GtkWidget* w : {share_btn_, sec_w(sec_badge_), forward_btn_, downloads_btn_, cmd_toggle_btn_, passwords_btn_, ai_btn_,
                         home_btn_, bookmark_btn_, privacy_btn_, extensions_btn_}) {
        const int rank = homebar_fit_rank(w);
        if (rank > 0 && rank <= homebar_fit_tier_) out.push_back(w);
    }
    return out;
}

// The width a toolbar button needs. GTK says 0 for a hidden widget, which made the bar look wide enough for the buttons
// it had just hidden: they came back, did not fit, and so on. A hidden button counts with its last visible width.
int BrowserApp::homebar_fit_width(GtkWidget* w) {
    constexpr const char* kKey = "homebar-fit-width";
    if (gtk_widget_get_visible(w)) {
        gint min_w = 0, nat_w = 0;
        gtk_widget_get_preferred_width(w, &min_w, &nat_w);
        g_object_set_data(w, kKey, reinterpret_cast<gpointer>(static_cast<intptr_t>(min_w)));
        return min_w;
    }
    const int last = static_cast<int>(reinterpret_cast<intptr_t>(g_object_get_data(w, kKey)));
    return last > 0 ? last : 38;
}

// Hides the buttons of the current tier and brings back the ones a wider window has room for again. Only buttons
// this function hid itself come back, so a button that is off for another reason (setting, toolbar style) stays off.
void BrowserApp::apply_homebar_fit() {
    for (GtkWidget* w : {share_btn_, sec_w(sec_badge_), forward_btn_, downloads_btn_, cmd_toggle_btn_, passwords_btn_, ai_btn_,
                         home_btn_, bookmark_btn_, privacy_btn_, extensions_btn_}) {
        const int rank = homebar_fit_rank(w);
        if (rank == 0) continue;
        const auto took = std::find(homebar_fit_took_.begin(), homebar_fit_took_.end(), w);
        if (rank <= homebar_fit_tier_) {
            if (gtk_widget_get_visible(w)) {
                homebar_fit_width(w);  // remembers it
                gtk_widget_hide(w);
                if (took == homebar_fit_took_.end()) homebar_fit_took_.push_back(w);
            }
        } else if (took != homebar_fit_took_.end()) {
            homebar_fit_took_.erase(took);
            const bool off = (w == passwords_btn_ && !config_.password_manager_enabled) || (w == cmd_toggle_btn_ && !config_.vim_mode_enabled);
            if (!off) gtk_widget_show(w);
        }
    }
    update_downloads_button();  // has its own rule (shown only once a download exists)
}

// Picks the fit tier from what the bar really needs, not from fixed window widths: the needed width changes with
// the UI scale, the toolbar style, tabs in the toolbar and which buttons the user has at all.
void BrowserApp::fit_homebar_to_window() {
    if (!window_ || !home_bar_) return;
    GtkWidget* host = home_bar_scroll_ ? home_bar_scroll_ : window_;
    const int avail = gtk_widget_get_allocated_width(host);
    if (avail <= 1) return;  // not laid out yet
    const double sc = std::clamp(config_.ui_scale, 0.5, 3.0);
    auto px = [sc](int base) { return static_cast<int>(std::lround(base * sc)); };
    const int gap = 6;       // box spacing between two children
    int fixed = px(20);      // the bar's own side padding
    int extra[4] = {0, 0, 0, 0};  // extra[r]: width of the rank-r buttons that are shown or would come back
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(home_bar_));
    for (GList* k = kids; k; k = k->next) {
        auto* w = static_cast<GtkWidget*>(k->data);
        const bool visible = gtk_widget_get_visible(w);
        const int rank = homebar_fit_rank(w);
        if (rank > 0) {
            const bool taken = std::find(homebar_fit_took_.begin(), homebar_fit_took_.end(), w) != homebar_fit_took_.end();
            if (visible || taken) extra[rank] += homebar_fit_width(w) + gap;
            continue;
        }
        if (!visible) continue;
        gint min_w = 0, nat_w = 0;
        gtk_widget_get_preferred_width(w, &min_w, &nat_w);
        // The address bar keeps a width one can still read and type in; tabs in the toolbar keep their smallest share.
        if (w == url_entry_) min_w = std::max(static_cast<int>(min_w), px(240)) + 4;
        else if (w == tab_bar_) min_w = px(140);
        fixed += min_w + gap;
    }
    g_list_free(kids);
    auto need = [&](int tier) {
        int n = fixed;
        for (int r = tier + 1; r <= 3; ++r) n += extra[r];
        return n;
    };
    int tier = 3;
    for (int t = 0; t <= 3; ++t) {
        // Buttons come back only with a little room to spare, so a width right on an edge does not flicker.
        const int spare = t < homebar_fit_tier_ ? px(16) : 0;
        if (need(t) + spare <= avail) { tier = t; break; }
    }
    if (tier == homebar_fit_tier_) return;
    homebar_fit_tier_ = tier;
    apply_homebar_fit();
}

void BrowserApp::arrange_toolbar(const std::string& toolbar, const std::string& pos, const std::string& newtab) {
    // Order and hidden buttons come from the rules all ports share (chrome_layout.hpp).
    const chrome::ToolbarPlan plan = chrome::toolbar_plan(toolbar, pos, newtab);
    const bool inline_tabs = plan.inline_tabs;
    const bool centered = plan.centered;
    auto widget = [&](chrome::Item it) -> GtkWidget* {
        using I = chrome::Item;
        switch (it) {
            case I::Back: return back_btn_;          case I::Forward: return forward_btn_;
            case I::Reload: return reload_btn_;      case I::Home: return home_btn_;
            case I::Security: return sec_w(sec_badge_);     case I::Address: return url_entry_;
            case I::Bookmark: return bookmark_btn_;  case I::Downloads: return downloads_btn_;
            case I::Share: return share_btn_;        case I::Passwords: return passwords_btn_;
            case I::Ai: return ai_btn_;
            case I::Privacy: return privacy_btn_;    case I::Command: return cmd_toggle_btn_;
            case I::Settings: return settings_btn_;  case I::Extensions: return extensions_btn_;
            case I::Menu: return menu_btn_;          case I::InlineTabs: return tab_bar_;
            case I::NewTab: return new_tab_btn_;     case I::SpacerLeft: return tb_spacer_l_;
            case I::SpacerRight: return tb_spacer_r_;
        }
        return nullptr;
    };
    struct Slot { GtkWidget* w; bool expand; guint pad; };
    std::vector<Slot> order;
    for (const auto& s : plan.order) {
        if (GtkWidget* w = widget(s.item)) order.push_back({w, s.expand, s.item == chrome::Item::Address ? 2u : 0u});
    }
    std::vector<GtkWidget*> hidden;
    for (chrome::Item it : plan.hidden) if (GtkWidget* w = widget(it)) hidden.push_back(w);

    for (size_t i = 0; i < order.size(); ++i) {
        beta_move_into_box(order[i].w, home_bar_, static_cast<gint>(i), order[i].expand, order[i].pad);
    }
    // [fix2] 2: the zoom chip is not part of the plan; keep it right of the address bar (the loop above would leave it at the end).
    if (g_zoom_box && gtk_widget_get_parent(g_zoom_box) == home_bar_) {
        for (size_t i = 0; i < order.size(); ++i) {
            if (order[i].w == url_entry_) { gtk_box_reorder_child(reinterpret_cast<GtkBox*>(home_bar_), g_zoom_box, static_cast<gint>(i) + 1); break; }
        }
    }

    // Address width: centred caps at ~760px between the spacers; inline keeps a usable minimum.
    auto* entry = reinterpret_cast<GtkEntry*>(url_entry_);
    // A small minimum (instead of GTK's 150px default) lets the bar fit narrow tiled windows; it still expands.
    gtk_entry_set_width_chars(entry, (centered || inline_tabs) ? 24 : 8);
    gtk_entry_set_max_width_chars(entry, centered ? 96 : -1);

    homebar_fit_took_.clear();  // every button is shown again below; apply_homebar_fit() hides what does not fit
    for (GtkWidget* w : {forward_btn_, home_btn_, sec_w(sec_badge_), bookmark_btn_, passwords_btn_, ai_btn_, privacy_btn_, settings_btn_, extensions_btn_}) {
        if (w) gtk_widget_show(w);
    }
    if (cmd_toggle_btn_) {
        if (config_.vim_mode_enabled) gtk_widget_show(cmd_toggle_btn_);
        else gtk_widget_hide(cmd_toggle_btn_);
    }
    for (GtkWidget* w : hidden) if (w) gtk_widget_hide(w);
    if (!config_.password_manager_enabled && passwords_btn_) gtk_widget_hide(passwords_btn_);
    if (share_btn_) gtk_widget_hide(share_btn_);  // moved into the menu and the address-bar context menu
    update_downloads_button();                     // shown only once a download exists
    if (centered) { gtk_widget_show(tb_spacer_l_); gtk_widget_show(tb_spacer_r_); }
    else { gtk_widget_hide(tb_spacer_l_); gtk_widget_hide(tb_spacer_r_); }
    apply_homebar_fit();
}

// ==================== RESKINS AND EXTENSION ACTIONS ====================
void BrowserApp::reload_beta_pages(bool theme_changed) {
    refresh_ai_panel_if_stale();
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        const std::string& u = t->uri;
        if (u.rfind("perow://settings", 0) == 0) {
            load_uri_in_tab(t.get(), "perow://settings/?tab=beta");
        } else if (u.rfind("perow://home", 0) == 0 ||
                   (theme_changed && (u.rfind("perow://bookmarks", 0) == 0 || u.rfind("perow://downloads", 0) == 0 ||
                                      u.rfind("perow://history", 0) == 0 || u.rfind("perow://account", 0) == 0 ||
                                      u.rfind("perow://extensions", 0) == 0 || u.rfind("perow://reading", 0) == 0))) {
            webkit_web_view_reload(t->web_view);
        }
    }
}

void BrowserApp::run_extension_action(const std::string& payload) {
    const port::ExtAction act = port::find_ext_action(payload, extensions_.all());
    if (!act.ext) {
        if (!act.error.empty()) show_status_toast(act.error);
        return;
    }
    BrowserTab* target = nullptr;
    if (current_tab_ && is_web_uri(current_tab_->uri)) {
        target = current_tab_;
    } else if (last_web_tab_) {
        for (const auto& t : tabs_) {
            if (t.get() == last_web_tab_ && t->web_view && is_web_uri(t->uri)) { target = t.get(); break; }
        }
    }
    if (!target || !target->web_view) {
        show_status_toast("Open a website first: " + act.ext->name + " works on web pages");
        return;
    }
    if (target != current_tab_) select_tab(target);
    webkit_web_view_evaluate_javascript(target->web_view, act.script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    show_status_toast(act.ext->name + ": " + act.label, 2500);
}

void BrowserApp::reload_reskin_pages(const BrowserTab* skip) {
    refresh_ai_panel_if_stale();
    for (const auto& t : tabs_) {
        if (!t->web_view || t.get() == skip) continue;
        const std::string& u = t->uri;
        for (const char* p : {"perow://home", "perow://settings", "perow://reskins", "perow://extensions",
                              "perow://bookmarks", "perow://downloads", "perow://history", "perow://account", "perow://reading"}) {
            if (u.rfind(p, 0) == 0) { webkit_web_view_reload(t->web_view); break; }
        }
    }
}

void BrowserApp::switch_reskin(const std::string& id) {
    if (!beta::find_preset(id)) return;
    if (!config_.beta.is_installed(id) && !beta::dev_enabled()) {
        show_status_toast("Reskin not installed: " + reskin::display_name(id) + " (choose it in Reskins first)");
        return;
    }
    const std::string code = config_.beta.apply_preset(id);
    // The reskin brings its own colours only while the user has not picked colours separately.
    if (!code.empty() && config_.theme_follows_reskin) config_.import_shared_theme(code, true);
    // Back to Original: drop the reskin's theme too (a theme the user picked themselves stays).
    if (id == "classic" && reskin::theme_is_reskin_theme(config_)) config_.set_theme_by_name("obsidian");
    config_.save();
    apply_theme_css();
    apply_beta_layout();
    update_tab_styles();
    for (const auto& t : tabs_) update_tab_label(t.get());
    rebuild_user_scripts();
    sync_theme_to_webviews();
    reload_reskin_pages();
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast("RESKIN -> " + reskin::display_name(id), 3500);
}

void BrowserApp::send_reskin_vote(const std::string& payload) {
    const reskin::VoteRequest req = reskin::parse_vote_payload(payload);
    if (!req.ok) { show_status_toast("Vote not sent: " + req.error); return; }
    if (vote_in_flight_) { show_status_toast("Vote not sent: the previous vote is still being sent"); return; }
    // Whole-browser Tor: the vote goes through Tor as well, or not at all.
    std::string proxy;
    if (config_.tor_whole_browser) {
        if (active_tor_proxy_uri_.rfind("socks5://", 0) != 0) { show_status_toast("Vote not sent: Tor proxy is not ready"); return; }
        proxy = "socks5h://" + active_tor_proxy_uri_.substr(9);
    }
    if (!beta::valid_vote_id(config_.beta.vote_id)) config_.beta.vote_id = reskin::new_vote_id();
    const std::string json = reskin::build_vote_json(config_.beta.vote_id, req.favourite, req.picks, updater::kHorEyeUsVersion);
    if (json.empty()) { show_status_toast("Vote not sent: invalid vote"); return; }
    const std::string previous = config_.beta.voted;
    config_.beta.vote_consent = true;
    config_.beta.voted = req.voted_text();
    config_.save();
    vote_in_flight_ = true;
    show_status_toast("Sending anonymous vote...", 2500);
    auto alive = app_alive_flag();
    const std::string url = reskin::vote_url();
    std::thread([this, alive, url, json, proxy, previous]() {
        std::string err;
        const bool ok = updater::post_json(url, json, err, proxy);
        struct UiMsg { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; bool ok; std::string err; std::string previous; };
        g_idle_add(+[](gpointer d) -> gboolean {
            std::unique_ptr<UiMsg> m(static_cast<UiMsg*>(d));
            if (!m->alive || !m->alive->load()) return 0;
            BrowserApp* app = m->app;
            app->vote_in_flight_ = false;
            if (m->ok) {
                app->show_status_toast("Vote counted, thank you", 5000);
            } else {
                app->config_.beta.voted = m->previous;  // nothing was counted; keep the old state
                app->config_.save();
                app->show_status_toast("Vote not sent: " + m->err, 7000);
            }
            for (const auto& t : app->tabs_) {
                if (t->web_view && (t->uri.rfind("perow://reskins", 0) == 0 || t->uri.rfind("perow://settings", 0) == 0))
                    webkit_web_view_reload(t->web_view);
            }
            return 0;
        }, new UiMsg{this, alive, ok, err, previous});
    }).detach();
}

// ==================== AI COMPANION: HIDDEN BROWSER ====================
// Invisible browser window for the AI companion (browse_page tool).
// A WebKit view that is never shown: private (ephemeral) session, no popups, loads one page with its scripts and hands
// back the visible text. Everything WebKit-related runs on the GTK thread; the agent thread only waits (with a timeout).
namespace {
struct HiddenJob {
    std::mutex m;
    std::condition_variable cv;
    bool done = false, ok = false, loaded = false;
    std::string text, err;
    std::string url, ua, shot;  // shot: PNG path when a picture of the page is wanted
    WebKitWebView* view = nullptr;
    GtkWidget* win = nullptr;   // offscreen window that gives the view a size (never on screen)
    guint t_total = 0, t_read = 0;
    std::shared_ptr<std::atomic<bool>> alive;
};
std::mutex g_hidden_mu;
std::map<uintptr_t, std::shared_ptr<HiddenJob>> g_hidden_jobs;

std::shared_ptr<HiddenJob> hidden_find(gpointer id) {
    std::lock_guard<std::mutex> lk(g_hidden_mu);
    auto it = g_hidden_jobs.find(reinterpret_cast<uintptr_t>(id));
    return it == g_hidden_jobs.end() ? nullptr : it->second;
}
// GTK thread. Tears the view down once and wakes the waiting agent thread.
void hidden_finish(const std::shared_ptr<HiddenJob>& job, uintptr_t id, bool ok, std::string text, std::string err) {
    {
        std::lock_guard<std::mutex> lk(job->m);
        if (job->done) return;
        job->done = true; job->ok = ok; job->text = std::move(text); job->err = std::move(err);
    }
    if (job->t_total) { g_source_remove(job->t_total); job->t_total = 0; }
    if (job->t_read) { g_source_remove(job->t_read); job->t_read = 0; }
    if (job->win) { gtk_widget_destroy(job->win); job->win = nullptr; job->view = nullptr; }
    else if (job->view) { gtk_widget_destroy(reinterpret_cast<GtkWidget*>(job->view)); job->view = nullptr; }
    { std::lock_guard<std::mutex> lk(g_hidden_mu); g_hidden_jobs.erase(id); }
    job->cv.notify_all();
}
void hidden_start(const std::shared_ptr<HiddenJob>& job, uintptr_t id) {
    WebKitWebsiteDataManager* hidden_wdm = webkit_website_data_manager_new_ephemeral();
    WebKitWebContext* ctx = webkit_web_context_new_with_website_data_manager(hidden_wdm);
    job->view = reinterpret_cast<WebKitWebView*>(g_object_new(webkit_web_view_get_type(), "web-context", ctx, nullptr));
    g_object_unref(ctx);
    g_object_unref(hidden_wdm);  // the context holds its own reference; do not leak the manager
    job->win = gtk_offscreen_window_new();
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(job->win), 1280, 900);
    gtk_container_add(reinterpret_cast<GtkContainer*>(job->win), reinterpret_cast<GtkWidget*>(job->view));
    gtk_widget_show_all(job->win);
    if (WebKitSettings* st = webkit_web_view_get_settings(job->view)) {
        webkit_settings_set_user_agent(st, job->ua.c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(st, 0);
    }
    horeyeus_signal_connect(job->view, "load-changed", reinterpret_cast<GCallback>(+[](WebKitWebView*, WebKitLoadEvent ev, gpointer p) {
        auto j = hidden_find(p);
        if (!j || ev != WEBKIT_LOAD_FINISHED || j->loaded) return;
        j->loaded = true;
        // Let the page's own scripts build the content before reading it.
        j->t_read = g_timeout_add(1800, +[](gpointer p2) -> gboolean {
            auto j2 = hidden_find(p2);
            if (!j2 || !j2->view) return 0;
            j2->t_read = 0;
            const gchar* uri = webkit_web_view_get_uri(j2->view);
            if (!ai::is_public_http_url(uri ? uri : "", false)) {
                hidden_finish(j2, reinterpret_cast<uintptr_t>(p2), false, "", "the page redirected to a blocked address");
                return 0;
            }
            webkit_web_view_evaluate_javascript(
                j2->view, "(function(){try{return document.body?document.body.innerText:'';}catch(_){return '';}})()", -1,
                nullptr, nullptr, nullptr,
                +[](GObject* src, GAsyncResult* res, gpointer p3) {
                    auto j3 = hidden_find(p3);
                    GError* err = nullptr;
                    JSCValue* val = webkit_web_view_evaluate_javascript_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
                    if (err) g_error_free(err);
                    std::string txt;
                    if (val && jsc_value_is_string(val)) {
                        gchar* c = jsc_value_to_string(val);
                        if (c) { txt = c; g_free(c); }
                    }
                    if (!j3) return;
                    if (j3->shot.empty()) { hidden_finish(j3, reinterpret_cast<uintptr_t>(p3), true, std::move(txt), ""); return; }
                    j3->text = std::move(txt);  // kept until the picture is taken
                    webkit_web_view_get_snapshot(
                        j3->view, WEBKIT_SNAPSHOT_REGION_FULL_DOCUMENT, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr,
                        +[](GObject* src2, GAsyncResult* res2, gpointer p4) {
                            auto j4 = hidden_find(p4);
                            if (!j4) return;
                            GError* e2 = nullptr;
                            cairo_surface_t* surf = webkit_web_view_get_snapshot_finish(reinterpret_cast<WebKitWebView*>(src2), res2, &e2);
                            if (e2) g_error_free(e2);
                            bool saved = false;
                            if (surf) {
                                // Very tall pages are cut off instead of eating all memory.
                                saved = cairo_image_surface_get_height(surf) <= 20000 && cairo_surface_write_to_png(surf, j4->shot.c_str()) == 0;
                                cairo_surface_destroy(surf);
                            }
                            std::string t2 = j4->text;
                            hidden_finish(j4, reinterpret_cast<uintptr_t>(p4), saved, std::move(t2), saved ? "" : "could not take a picture of the page");
                        },
                        p3);
                },
                p2);
            return 0;
        }, p);
    }), reinterpret_cast<gpointer>(id));
    horeyeus_signal_connect(job->view, "load-failed", reinterpret_cast<GCallback>(+[](WebKitWebView*, WebKitLoadEvent, gchar*, GError*, gpointer p) -> gboolean {
        if (auto j = hidden_find(p)) hidden_finish(j, reinterpret_cast<uintptr_t>(p), false, "", "the page could not be loaded");
        return 1;
    }), reinterpret_cast<gpointer>(id));
    job->t_total = g_timeout_add(25000, +[](gpointer p) -> gboolean {
        if (auto j = hidden_find(p)) { j->t_total = 0; hidden_finish(j, reinterpret_cast<uintptr_t>(p), false, "", "the page took too long"); }
        return 0;
    }, reinterpret_cast<gpointer>(id));
    webkit_web_view_load_uri(job->view, job->url.c_str());
}
}  // namespace

// ==================== USER AGENT, THEME SYNC AND MEDIA SETTINGS ====================
std::string BrowserApp::build_user_agent() const {
    return "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/605.1.15 (KHTML, like Gecko) " +
           user_agent_product(updater::kHorEyeUsVersion) + " (Theme/" + config_.theme_name() + ")";
}

void BrowserApp::sync_theme_to_webviews() {
    std::string ua = build_user_agent();
    std::string tname = config_.theme_name();
    std::string acct_js = account_.is_signed_in()
        ? ("{signedIn:true,username:" + ExtensionsManager::js_string_literal(account_.username) +
           ",karma:" + std::to_string(account_.karma) + "}")
        : "{signedIn:false,username:'',karma:0}";
    std::string js =
        "(function(){try{"
        "window.__HOREYEUS_VIM_MODE__=" + std::string(config_.vim_mode_enabled ? "true" : "false") + ";"
        "window.__HOREYEUS_AUTO_FS_VIDEO__=" + std::string(config_.auto_fullscreen_videos ? "true" : "false") + ";"
        "window.__HOREYEUS_SMOOTH_MEDIA__=" + std::string(config_.smooth_media_playback ? "true" : "false") + ";"
        "window.__HOREYEUS_THEME__=" + ExtensionsManager::js_string_literal(tname) + ";"
        "window.__HOREYEUS_ACCOUNT__=" + acct_js + ";"
        "window.__HOREYEUS_BROWSER__=Object.assign(window.__HOREYEUS_BROWSER__||{},{product:'HorEYEuS',tier:'Unified',version:'" + std::string(updater::kHorEyeUsVersion) + "',theme:window.__HOREYEUS_THEME__});"
        "window.dispatchEvent(new CustomEvent('horeyeus-theme-change',{detail:{theme:window.__HOREYEUS_THEME__}}));"
        "}catch(_){}})();" + reskin::build_skin_broadcast_js(config_);
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        WebKitSettings* st = webkit_web_view_get_settings(t->web_view);
        if (st) {
            // a site with its own user agent keeps it (isolated and Tor tabs never have one)
            const std::string site_ua = site_ua_for(t->uri, t->isolated || t->tor_enabled || config_.tor_whole_browser);
            webkit_settings_set_user_agent(st, (site_ua.empty() ? ua : site_ua).c_str());
        }
        if (t->udp) continue;
        webkit_web_view_evaluate_javascript(t->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
    if (ai_panel_tab_ && ai_panel_tab_->web_view) {
        if (WebKitSettings* st = webkit_web_view_get_settings(ai_panel_tab_->web_view)) webkit_settings_set_user_agent(st, ua.c_str());
        webkit_web_view_evaluate_javascript(ai_panel_tab_->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        refresh_ai_panel_if_stale();  // the panel page has its colours baked in
    }
}

void BrowserApp::sync_popup_setting_to_webviews() {
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        if (t->udp) { if (WebKitSettings* st = webkit_web_view_get_settings(t->web_view)) webkit_settings_set_javascript_can_open_windows_automatically(st, config_.allow_popups ? 1 : 0); continue; }
        apply_site_view_settings(t->web_view, t->uri, t->isolated, t->tor_enabled || config_.tor_whole_browser, build_user_agent(), config_.allow_popups);
    }
}

void BrowserApp::apply_media_settings(WebKitSettings* settings) {
    if (!settings) return;
    webkit_settings_set_enable_dns_prefetching(settings, 0);
    webkit_settings_set_enable_hyperlink_auditing(settings, 0);
    webkit_settings_set_enable_developer_extras(settings, 1);
    webkit_settings_set_enable_fullscreen(settings, 1);
    webkit_settings_set_enable_media(settings, 1);
    webkit_settings_set_enable_mediasource(settings, 1);
    webkit_settings_set_enable_media_capabilities(settings, 1);
    webkit_settings_set_enable_webaudio(settings, 1);
    webkit_settings_set_enable_webgl(settings, 1);
    webkit_settings_set_enable_encrypted_media(settings, 1);
    webkit_settings_set_enable_site_specific_quirks(settings, 1);
    webkit_settings_set_enable_page_cache(settings, 1);
    webkit_settings_set_media_playback_allows_inline(settings, 1);
    webkit_settings_set_media_playback_requires_user_gesture(settings, 0);
    webkit_settings_set_enable_smooth_scrolling(settings, config_.smooth_scrolling ? 1 : 0);
    // [fix] item 3: the smallest text size is for web pages only; apply_site_view_settings sets it per page (browser pages keep 0).
    g_min_font_px = config_.min_font_size;
    webkit_settings_set_minimum_font_size(settings, 0);
    webkit_settings_set_enable_accelerated_2d_canvas(
        settings, (config_.smooth_media_playback || config_.hardware_acceleration) ? 1 : 0);
    webkit_settings_set_hardware_acceleration_policy(
        settings,
        config_.hardware_acceleration ? WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS
                                      : WEBKIT_HARDWARE_ACCELERATION_POLICY_ON_DEMAND);
}

void BrowserApp::sync_media_settings_to_webviews() {
    std::string js =
        "(function(){try{"
        "window.__HOREYEUS_AUTO_FS_VIDEO__=" + std::string(config_.auto_fullscreen_videos ? "true" : "false") + ";"
        "window.__HOREYEUS_SMOOTH_MEDIA__=" + std::string(config_.smooth_media_playback ? "true" : "false") + ";"
        "}catch(_){}})();";
    for (const auto& t : tabs_) {
        if (!t->web_view) continue;
        apply_media_settings(webkit_web_view_get_settings(t->web_view));
        if (t->udp) continue;
        apply_site_view_settings(t->web_view, t->uri, t->isolated, t->tor_enabled || config_.tor_whole_browser, build_user_agent(), config_.allow_popups);
        webkit_web_view_evaluate_javascript(t->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
    if (ai_panel_tab_ && ai_panel_tab_->web_view) apply_media_settings(webkit_web_view_get_settings(ai_panel_tab_->web_view));
}

// ==================== FULLSCREEN ====================
void BrowserApp::enter_media_fullscreen(WebKitWebView* view, bool from_auto_media) {
    if (!window_) return;
    const bool fs_first_entry = !is_html_fullscreen_;  // [keys] B62
    if (!is_html_fullscreen_) {
        fs_restore_panel_ = (privacy_panel_ && gtk_widget_is_visible(privacy_panel_));
        fs_restore_split_ = (split_container_ && gtk_widget_is_visible(split_container_));
        fs_restore_notebook_ = (notebook_ && gtk_widget_is_visible(notebook_));
    }
    is_html_fullscreen_ = true;
    is_auto_media_fullscreen_ = from_auto_media;
    fullscreen_view_ = view;

    if (tab_bar_) gtk_widget_hide(tab_bar_);
    if (win_row_) gtk_widget_hide(win_row_);
    if (home_bar_scroll_) gtk_widget_hide(home_bar_scroll_);
    apply_bookmarks_bar();
    if (load_bar_) gtk_widget_hide(load_bar_);
    if (find_bar_) gtk_widget_hide(find_bar_);
    if (site_bar_) gtk_widget_hide(site_bar_);
    if (cmd_bar_) gtk_widget_hide(cmd_bar_);
    if (toast_bar_) gtk_widget_hide(toast_bar_);
    if (privacy_panel_) gtk_widget_hide(privacy_panel_);

    if (fs_restore_split_) {
        if (split_tab_ && split_tab_->web_view == view) {
            if (notebook_) gtk_widget_hide(notebook_);
            if (split_bar_) gtk_widget_hide(split_bar_);
        } else {
            if (split_container_) gtk_widget_hide(split_container_);
        }
    }

    gtk_style_context_add_class(gtk_widget_get_style_context(window_), "horeyeus-fullscreen");
    gtk_window_fullscreen(reinterpret_cast<GtkWindow*>(window_));
    if (view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(view));
    // [keys] B62: the toast bar was hidden above, so the hint is shown again after it
    if (fs_first_entry && !is_window_fullscreen_) show_status_toast("Press F11 or Esc to exit full screen", 3000);
}

void BrowserApp::leave_media_fullscreen(bool notify_js) {
    if (!is_html_fullscreen_) return;
    WebKitWebView* prev_view = fullscreen_view_;
    is_html_fullscreen_ = false;
    is_auto_media_fullscreen_ = false;
    fullscreen_view_ = nullptr;

    if (window_) {
        gtk_style_context_remove_class(gtk_widget_get_style_context(window_), "horeyeus-fullscreen");
    }
    if (!is_window_fullscreen_) {
        if (tab_bar_) gtk_widget_show(tab_bar_);
        if (win_row_) gtk_widget_show(win_row_);
        if (home_bar_scroll_) gtk_widget_show(home_bar_scroll_);
        apply_bookmarks_bar();
        if (window_) gtk_window_unfullscreen(reinterpret_cast<GtkWindow*>(window_));
    }
    if (notebook_ && fs_restore_notebook_) gtk_widget_show(notebook_);
    if (fs_restore_split_ && split_tab_) {
        if (split_bar_) gtk_widget_show(split_bar_);
        if (split_container_) gtk_widget_show(split_container_);
    }
    if (fs_restore_panel_ && privacy_panel_) gtk_widget_show(privacy_panel_);
    fs_restore_panel_ = false;
    fs_restore_split_ = false;
    fs_restore_notebook_ = false;

    if (notify_js && prev_view) {
        for (const auto& t : tabs_) {
            if (t->web_view == prev_view) {
                webkit_web_view_evaluate_javascript(
                    prev_view,
                    "try{if(window.__horeyeusExitMediaFs)window.__horeyeusExitMediaFs();}catch(_){}",
                    -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                break;
            }
        }
    }
    if (current_tab_ && current_tab_->web_view) {
        gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
    }
}

void BrowserApp::toggle_browser_fullscreen() {
    if (!window_) return;
    if (is_html_fullscreen_) {
        leave_media_fullscreen(true);
        return;
    }
    is_window_fullscreen_ = !is_window_fullscreen_;
    if (is_window_fullscreen_) {
        if (tab_bar_) gtk_widget_hide(tab_bar_);
        if (win_row_) gtk_widget_hide(win_row_);
        if (home_bar_scroll_) gtk_widget_hide(home_bar_scroll_);
        apply_bookmarks_bar();
        gtk_style_context_add_class(gtk_widget_get_style_context(window_), "horeyeus-fullscreen");
        gtk_window_fullscreen(reinterpret_cast<GtkWindow*>(window_));
        show_status_toast("Press F11 or Esc to exit full screen", 3000);  // [keys] B62
    } else {
        gtk_style_context_remove_class(gtk_widget_get_style_context(window_), "horeyeus-fullscreen");
        gtk_window_unfullscreen(reinterpret_cast<GtkWindow*>(window_));
        if (tab_bar_) gtk_widget_show(tab_bar_);
        if (win_row_) gtk_widget_show(win_row_);
        if (home_bar_scroll_) gtk_widget_show(home_bar_scroll_);
        apply_bookmarks_bar();
    }
}

// ==================== USER SCRIPTS AND LIVE EXTENSIONS ====================
void BrowserApp::rebuild_user_scripts() {
    if (!ucm_) return;
    std::vector<WebKitUserContentManager*> managers{ucm_};
    for (auto& tab : tabs_) if(tab->content_manager) managers.push_back(tab->content_manager);
    if (ai_panel_tab_ && ai_panel_tab_->content_manager) managers.push_back(ai_panel_tab_->content_manager);
    for (auto* manager : managers) {
    webkit_user_content_manager_remove_all_scripts(manager);
    // A goudp:// app holds the chat identity: no extension or other script may run beside it.
    if (std::any_of(tabs_.begin(), tabs_.end(), [manager](const auto& t) { return t->udp && t->content_manager == manager; }))
        continue;
    webkit_user_content_manager_remove_all_filters(manager);
    if (g_filter) webkit_user_content_manager_add_filter(manager, g_filter);

    WebKitUserScript* boot = webkit_user_script_new(
        kBootUserScript, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(manager, boot);
    webkit_user_script_unref(boot);

    // PEROW Passkeys shim: top frame only, document start, carries the per-session token.
    if (passkeys_ && !passkeys_->shim_script().empty()) {
        WebKitUserScript* pk = webkit_user_script_new(
            passkeys_->shim_script().c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, pk);
        webkit_user_script_unref(pk);
    }

    std::string acct_js = account_.is_signed_in()
        ? ("{signedIn:true,username:" + ExtensionsManager::js_string_literal(account_.username) +
           ",karma:" + std::to_string(account_.karma) + "}")
        : "{signedIn:false,username:'',karma:0}";
    std::string theme_boot =
        "(function(){window.__HOREYEUS_VIM_MODE__=" + std::string(config_.vim_mode_enabled ? "true" : "false") + ";"
        "window.__HOREYEUS_AUTO_FS_VIDEO__=" + std::string(config_.auto_fullscreen_videos ? "true" : "false") + ";"
        "window.__HOREYEUS_SMOOTH_MEDIA__=" + std::string(config_.smooth_media_playback ? "true" : "false") + ";"
        "window.__HOREYEUS_THEME__=" + ExtensionsManager::js_string_literal(config_.theme_name()) + ";"
        "window.__HOREYEUS_ACCOUNT__=" + acct_js + ";"
        "window.__HOREYEUS_BROWSER__={product:'HorEYEuS',tier:'Unified',version:'" + std::string(updater::kHorEyeUsVersion) + "',theme:window.__HOREYEUS_THEME__,bridge:true};})();" +
        reskin::build_skin_broadcast_js(config_);
    WebKitUserScript* tscript = webkit_user_script_new(
        theme_boot.c_str(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(manager, tscript);
    webkit_user_script_unref(tscript);

    std::string ext_bundle = extensions_.build_all_active_script();
    if (!ext_bundle.empty()) {
        WebKitUserScript* escript = webkit_user_script_new(
            ext_bundle.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, escript);
        webkit_user_script_unref(escript);
    }

    // Web pages only (the guard in web_pages_only_js): scroll position memory, and the vim-style keys when vim mode is on.
    {
        const std::string scroll_js = web_pages_only_js(scroll_save_js());
        WebKitUserScript* sscript = webkit_user_script_new(
            scroll_js.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, sscript);
        webkit_user_script_unref(sscript);
    }
    // Text-fragment links (#:~:text=) that the engine did not scroll to itself, and video speed keys in every frame.
    {
        const std::string tf_js = web_pages_only_js(text_fragment_scroll_js());
        WebKitUserScript* tfs = webkit_user_script_new(tf_js.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                       WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, tfs);
        webkit_user_script_unref(tfs);
        const std::string speed_js = web_pages_only_js(video_speed_js());
        WebKitUserScript* vsp = webkit_user_script_new(speed_js.c_str(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
                                                       WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, vsp);
        webkit_user_script_unref(vsp);
    }
    // "Use a strong password" button on sign-up forms: only with the password manager on; the page asks, the browser answers.
    if (config_.password_manager_enabled) {
        const std::string offer_js = web_pages_only_js(new_password_offer_js());
        WebKitUserScript* pscript = webkit_user_script_new(
            offer_js.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, pscript);
        webkit_user_script_unref(pscript);
    }
    // [fix] item 1: mouse gestures are recognised by the host (attach_mouse_gestures), not by a page script: on WebKitGTK the page
    // never sees the drag (contextmenu fires on the button press and the menu then grabs the pointer).
    if (config_.vim_mode_enabled) {
        const std::string vim_js = web_pages_only_js(vim_scroll_js());
        WebKitUserScript* vscript = webkit_user_script_new(
            vim_js.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
        webkit_user_content_manager_add_script(manager, vscript);
        webkit_user_script_unref(vscript);
    }
    }
    g_force_dark_on = config_.force_dark_web;
}

void BrowserApp::apply_extension_live_to_all_tabs(const HoreyeusExtension& ext) {
    std::string script = ExtensionsManager::build_live_apply_script(ext);
    for (const auto& t : tabs_) {
        if (!t->web_view || t->udp || t->uri.rfind("perow://", 0) == 0) continue;
        webkit_web_view_evaluate_javascript(t->web_view, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

void BrowserApp::remove_extension_live_from_all_tabs(const std::string& ext_id) {
    std::string script = ExtensionsManager::build_live_remove_script(ext_id);
    for (const auto& t : tabs_) {
        if (!t->web_view || t->udp || t->uri.rfind("perow://", 0) == 0) continue;
        webkit_web_view_evaluate_javascript(t->web_view, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    }
}

// ==================== BUILT-IN PAGES, SHARING AND PAGE ACTIONS ====================
void BrowserApp::open_settings(const std::string& tab) {
    std::string target = "perow://settings/";
    if (tab == "extensions") target = "perow://extensions/";
    else if (tab == "themes" || tab == "privacy" || tab == "account" || tab == "advanced" || tab == "beta" || tab == "reskins" ||
             tab == "appearance" || tab == "browsing" || tab == "corners" || tab == "site-modes" || tab == "security" || tab == "tabs" ||
             tab == "shortcuts") {
        target = "perow://settings/?tab=" + tab;
    }
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://settings", 0) == 0 || t->uri.rfind("perow://extensions", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), target);
            return;
        }
    }
    open_tab(target, true);
}

void BrowserApp::open_downloads_page() {
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://downloads", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), "perow://downloads/");
            return;
        }
    }
    open_tab("perow://downloads/", true);
}

void BrowserApp::open_history_page() {
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://history", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), "perow://history/");
            return;
        }
    }
    open_tab("perow://history/", true);
}

void BrowserApp::open_account_page() {
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://account", 0) == 0) {
            select_tab(t.get());
            load_uri_in_tab(t.get(), "perow://account/");
            return;
        }
    }
    open_tab("perow://account/", true);
}

void BrowserApp::copy_text_to_clipboard(const std::string& text) {
    if (text.empty()) return;
    GtkClipboard* cb = gtk_clipboard_get(gdk_atom_intern("CLIPBOARD", 0));
    if (cb) gtk_clipboard_set_text(cb, text.c_str(), static_cast<gint>(text.size()));
    GtkClipboard* prim = gtk_clipboard_get(gdk_atom_intern("PRIMARY", 0));
    if (prim) gtk_clipboard_set_text(prim, text.c_str(), static_cast<gint>(text.size()));
}

void BrowserApp::share_current_url(BrowserTab* tab) {
    const BrowserTab* shared = tab ? tab : current_tab_;
    if (!shared || shared->uri.empty()) {
        show_status_toast("No active link to copy.");
        return;
    }
    // [keys] A95: a small menu (Copy link, Copy as Markdown link, QR code) instead of copying at once. It opens on the
    // next idle turn so the popover or context menu that started it is gone first.
    struct ShareFor { BrowserApp* app; BrowserTab* tab; };  // tab nullptr = whichever tab is current
    g_idle_add(+[](gpointer d) -> gboolean {
        std::unique_ptr<ShareFor> from(static_cast<ShareFor*>(d));
        if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
        BrowserApp* app = from->app;
        if (from->tab && !app->tab_alive(from->tab)) return 0;
        const BrowserTab* shown = from->tab ? from->tab : app->current_tab_;
        if (!shown || shown->uri.empty()) return 0;
        struct ShareAct { BrowserApp* app; int kind; BrowserTab* tab; };
        GtkWidget* menu = gtk_menu_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(menu), "tab-menu");
        const char* labels[3] = {"Copy link", "Copy as Markdown link", "QR code"};
        for (int k = 0; k < 3; ++k) {
            GtkWidget* mi = gtk_menu_item_new_with_label(labels[k]);
            g_signal_connect_data(mi, "activate", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer p) {
                auto* a = static_cast<ShareAct*>(p);
                BrowserApp* app = a->app;
                if (a->tab && !app->tab_alive(a->tab)) return;
                BrowserTab* tab = a->tab ? a->tab : app->current_tab_;
                if (!tab || tab->uri.empty()) return;
                if (a->kind == 0) {
                    app->copy_text_to_clipboard(tab->uri);
                    app->show_status_toast("SHARE LINK COPIED -> " + tab->uri, 4500);
                } else if (a->kind == 1) {
                    app->copy_text_to_clipboard(markdown_link(tab->title, tab->uri));
                    app->show_status_toast("Markdown link copied", 3000);
                } else {
                    g_qr_url = tab->uri;
                    // The code opens in a tab of the same kind (isolated / Tor), so the address never reaches a standard tab.
                    for (const auto& t : app->tabs_)
                        if (t->uri.rfind("perow://qr", 0) == 0 && t->isolated == tab->isolated && t->tor_enabled == tab->tor_enabled) {
                            app->select_tab(t.get());
                            app->load_uri_in_tab(t.get(), "perow://qr/");
                            return;
                        }
                    app->open_tab("perow://qr/", true, tab->isolated, tab->tor_enabled);
                }
            }), new ShareAct{app, k, from->tab}, +[](gpointer p, void*) { delete static_cast<ShareAct*>(p); }, 0);
            gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(menu), mi);
        }
        gtk_widget_show_all(menu);
        gtk_menu_attach_to_widget(reinterpret_cast<GtkMenu*>(menu), app->url_entry_, nullptr);
        // [fix3] 1: this runs from an idle callback (no trigger event): gtk_menu_popup_at_pointer needs one and asserted.
        // Pop it up under the address bar instead (south-west of the widget, menu hangs from its north-west corner).
        gtk_menu_popup_at_widget(reinterpret_cast<GtkMenu*>(menu), app->url_entry_, 7, 1, nullptr);
        return 0;
    }, new ShareFor{this, tab});
}

// "Stay signed in on <site>": the menu switch and the button of the privacy panel.
void BrowserApp::toggle_save_current_site() {
    if (!current_tab_) return;
    if (current_tab_->tor_enabled || config_.tor_whole_browser) { show_status_toast("Nothing is kept while Tor is on.", 5000); return; }
    if (current_tab_->isolated) { show_status_toast("Isolated tabs always forget your sign-ins.", 5000); return; }
    const std::string host = PrivacyManager::extract_site_host(current_tab_->uri);
    if (host.empty()) { show_status_toast("Open a website first, then choose Stay signed in.", 5000); return; }
    const std::string site = site_modes::base_domain(host);
    WebKitCookieManager* cm = wdm_ ? webkit_website_data_manager_get_cookie_manager(wdm_) : nullptr;
    const bool on = !gtk_kept::is_on(config_, privacy_, site);
    const std::string message = gtk_kept::set_site(config_, privacy_, cm, site, on);
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(message, 5000);
    if (!on || !current_tab_->web_view || !gtk_kept::is_on(config_, privacy_, site)) return;
    // Switched on: the page's local storage is copied too, as before.
    struct SaveSiteCtx { BrowserApp* app; std::string host; std::shared_ptr<std::atomic<bool>> alive; };
    auto* ctx = new SaveSiteCtx{this, host, app_alive_flag()};
    webkit_web_view_evaluate_javascript(
        current_tab_->web_view,
        "(function(){try{return JSON.stringify(localStorage||{});}catch(_){return '{}';}})()",
        -1, nullptr, nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer data) {
            std::unique_ptr<SaveSiteCtx> c(static_cast<SaveSiteCtx*>(data));
            std::string json = "{}";
            GError* err = nullptr;
            JSCValue* val = webkit_web_view_evaluate_javascript_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
            if (err) g_error_free(err);
            if (val && jsc_value_is_string(val)) {
                gchar* s = jsc_value_to_string(val);
                if (s) { json = s; g_free(s); }
            }
            if (!c->alive || !c->alive->load()) return;
            if (gtk_kept::is_on(c->app->config_, c->app->privacy_, site_modes::base_domain(c->host)))
                c->app->privacy_.save_site_data(c->host, json);
        },
        ctx);
}

void BrowserApp::toggle_mute_current_tab() {
    toggle_mute_tab(current_tab_);
}

void BrowserApp::toggle_mute_tab(BrowserTab* tab) {
    if (!tab_alive(tab) || !tab->web_view) return;
    tab->muted = !tab->muted;
    webkit_web_view_set_is_muted(tab->web_view, tab->muted ? 1 : 0);
    update_tab_audio(tab);
    // The shortcut acts on the current tab, so only that one gets the hint.
    show_status_toast(!tab->muted ? "TAB UNMUTED" : tab == current_tab_ ? "TAB MUTED (Ctrl+M to unmute)" : "TAB MUTED", 3000);
}

void BrowserApp::duplicate_current_tab() {
    if (!current_tab_) return;
    open_tab(current_tab_->uri, true, current_tab_->isolated, current_tab_->tor_enabled);
}

// ==================== PINNED TABS ====================
std::vector<bool> BrowserApp::pinned_flags() const {
    std::vector<bool> flags;
    flags.reserve(tabs_.size());
    for (const auto& t : tabs_) flags.push_back(t->pinned);
    return flags;
}

size_t BrowserApp::pin_clamped_slot(BrowserTab* tab, size_t target) const {
    for (size_t i = 0; i < tabs_.size(); ++i)
        if (tabs_[i].get() == tab) return chrome::clamp_drop_slot(pinned_flags(), i, target);
    return target;
}

// Pinning moves the tab to the end of the pinned group, unpinning to the start of the others. The flag is set first,
// so the move (which keeps every tab inside its own group) accepts the new slot.
void BrowserApp::set_tab_pinned(BrowserTab* tab, bool pinned, bool announce) {
    if (!tab_alive(tab) || tab->pinned == pinned) return;
    size_t cur = tabs_.size();
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == tab) { cur = i; break; }
    if (cur >= tabs_.size()) return;
    const size_t slot = chrome::pin_slot(pinned_flags(), cur);
    tab->pinned = pinned;
    tab_move_to_index(tab, slot, true);
    update_tab_label(tab);
    update_tab_styles();
    update_tab_audio(tab);  // the speaker button comes back on unpin; this also refits the strip
    if (announce) show_status_toast(pinned ? "TAB PINNED" : "TAB UNPINNED", 2500);
}

void BrowserApp::toggle_pin_tab(BrowserTab* tab) {
    if (tab) set_tab_pinned(tab, !tab->pinned, true);
}

// Ctrl+W: a pinned tab is never closed by accident. It hands over to the next unpinned tab, or does nothing.
void BrowserApp::close_current_tab_guarded() {
    if (!current_tab_) return;
    if (!current_tab_->pinned) { close_tab(current_tab_); return; }
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].get() != current_tab_) continue;
        if (const auto next = chrome::next_unpinned(pinned_flags(), i)) select_tab(tabs_[*next].get());
        else show_status_toast("Pinned tab: unpin it first to close it.", 3000);
        return;
    }
}

void BrowserApp::close_other_tabs(BrowserTab* keep) {
    if (!tab_alive(keep)) return;
    size_t cur = tabs_.size();
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == keep) { cur = i; break; }
    if (cur >= tabs_.size()) return;
    std::vector<BrowserTab*> doomed;  // collect first: closing changes tabs_
    for (size_t i : chrome::close_others_slots(pinned_flags(), cur)) doomed.push_back(tabs_[i].get());
    select_tab(keep);
    for (BrowserTab* t : doomed) if (tab_alive(t)) close_tab(t);
}

void BrowserApp::close_tabs_to_the_right(BrowserTab* from) {
    if (!tab_alive(from)) return;
    size_t cur = tabs_.size();
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == from) { cur = i; break; }
    if (cur >= tabs_.size()) return;
    std::vector<BrowserTab*> doomed;
    for (size_t i : chrome::close_right_slots(pinned_flags(), cur)) doomed.push_back(tabs_[i].get());
    for (BrowserTab* t : doomed) if (tab_alive(t)) close_tab(t);
}

void BrowserApp::toggle_reader_mode() {
    if (!current_tab_ || !current_tab_->web_view) return;
    if (current_tab_->uri.rfind("perow://", 0) == 0) {
        show_status_toast("Reader mode works on websites, not on the pages of PEROW.", 6000);
        return;
    }
    if (current_tab_->udp) return;
    const reader_look::Look look = reader_look::from_config(config_);
    if (!current_tab_->reader_mode) {
        // The article reader first; when the page has no article it falls back to the plain CSS reader below.
        BrowserTab* tab = current_tab_;
        const bool allow_fallback = !g_reader_auto;
        g_reader_auto = false;
        // The command also closes an open article reader; the choice stored for a site (no fallback) only opens it.
        const std::string extract_js = reader_extract_js("Back to page", look, allow_fallback);
        eval_js_text(tab->web_view, extract_js, [this, tab, allow_fallback, look](WebKitWebView* v, bool, std::string answer) {
            if (!tab_alive(tab) || tab->web_view != v) return;
            if (answer == "closed") { show_status_toast("Reader mode closed", 2500); return; }
            if (answer == "true") { show_status_toast("Reader mode. Esc closes it. Set text and colours in Settings > Tabs and browsing.", 6000); return; }
            if (!allow_fallback) return;
            tab->reader_mode = true;
            const std::string css_js = port::reader_mode_script(config_.palette(), true, look);
            webkit_web_view_evaluate_javascript(v, css_js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
            show_status_toast("Reader mode. Choose it again to close it. Set text and colours in Settings > Tabs and browsing.", 6000);
        });
        return;
    }
    current_tab_->reader_mode = false;
    const std::string js = port::reader_mode_script(config_.palette(), false);
    webkit_web_view_evaluate_javascript(current_tab_->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    show_status_toast("Reader mode closed", 2500);
}

void BrowserApp::print_current_page() {
    if (!current_tab_ || !current_tab_->web_view) return;
    webkit_web_view_evaluate_javascript(current_tab_->web_view, "try{window.print();}catch(_){}", -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

// [save] A56/A65: Save page as (MHTML) and Save as PDF. Both ask for the file with a save dialog that confirms an overwrite;
// the suggested name is made from the title through port::sanitize_filename (page_save_name).
static std::string save_dialog_pick(GtkWidget* window, const char* title, const std::string& folder, const std::string& name) {
    GtkFileChooserNative* dlg = gtk_file_chooser_native_new(title, reinterpret_cast<GtkWindow*>(window),
                                                            1 /* GTK_FILE_CHOOSER_ACTION_SAVE */, "_Save", "_Cancel");
    auto* chooser = reinterpret_cast<GtkFileChooser*>(dlg);
    gtk_file_chooser_set_do_overwrite_confirmation(chooser, 1);
    gtk_file_chooser_set_current_folder(chooser, folder.c_str());
    gtk_file_chooser_set_current_name(chooser, name.c_str());
    std::string picked;
    if (gtk_native_dialog_run(reinterpret_cast<GtkNativeDialog*>(dlg)) == -3 /* GTK_RESPONSE_ACCEPT */) {
        if (gchar* n = gtk_file_chooser_get_filename(chooser)) { picked = n; g_free(n); }
    }
    g_object_unref(dlg);
    return picked;
}

// [save] A66/B91: a notice for a window that is not the focused one: the window manager is asked to flag it (urgency hint, shown
// in the task bar or tab bar); the flag is cleared again as soon as the window becomes active. Nothing when it is focused.
static void notice_window_if_unfocused(GtkWidget* window) {
    if (!window || gtk_window_is_active(reinterpret_cast<GtkWindow*>(window))) return;
    static bool connected = false;
    if (!connected) {
        connected = true;
        horeyeus_signal_connect(window, "notify::is-active", reinterpret_cast<GCallback>(+[](GObject* w, void*, gpointer) {
            if (gtk_window_is_active(reinterpret_cast<GtkWindow*>(w))) gtk_window_set_urgency_hint(reinterpret_cast<GtkWindow*>(w), 0);
        }), nullptr);
    }
    gtk_window_set_urgency_hint(reinterpret_cast<GtkWindow*>(window), 1);
}

// [save] A66/B91: a desktop notification through the freedesktop notification service on the session bus (GIO, no new library, no
// GApplication). Everything is asynchronous. `on_click` runs when the user clicks the notice (the "default" action), `on_unavailable`
// when there is no bus or no service (the caller then falls back to the toast and the window flag). Both run on the main thread and
// only while the app is alive. The texts come from web_notice_text/download_notice_text (plain, capped, body escaped).
static std::map<guint, std::function<void()>>& notice_click_map() {
    static std::map<guint, std::function<void()>> m;
    return m;
}

// [gaps] B91: labelled buttons of a notice (the D-Bus `actions` array): key (what ActionInvoked reports), label, what to run.
struct NoticeAction { std::string key, label; std::function<void()> run; };
static std::map<guint, std::vector<NoticeAction>>& notice_action_map() {
    static std::map<guint, std::vector<NoticeAction>> m;
    return m;
}

// [gaps] B91: "Open" / "Show in folder" of a finished download, from its own saved path (never from page input). Programs and
// scripts are not opened (the Downloads page rule); a file that is gone says so.
static void gaps_open_download(BrowserApp* app, const std::string& dest_path, bool show_folder) {
    if (!app || dest_path.empty()) return;
    std::error_code ec;
    const fs::path dest(dest_path);
    if (!fs::exists(dest, ec)) { app->show_status_toast("The file is gone: " + dest.filename().string(), 5000); return; }
    if (show_folder) { open_path_detached(dest.parent_path().string()); return; }
    if (!ui_gaps::download_openable(dest.filename().string())) {
        app->show_status_toast("Programs are not opened from here; use Show in folder.", 6000);
        return;
    }
    open_path_detached(dest.string());
}

static void desktop_notify(const NoticeText& text, std::function<void()> on_click, std::function<void()> on_unavailable,
                           std::vector<NoticeAction> actions = {}) {
    struct Ctx {
        std::shared_ptr<std::atomic<bool>> alive;
        NoticeText text;
        std::function<void()> click, unavailable;
        std::vector<NoticeAction> actions;  // [gaps] B91
    };
    auto* ctx = new Ctx{app_alive_flag(), text, std::move(on_click), std::move(on_unavailable), std::move(actions)};
    g_bus_get(2 /* G_BUS_TYPE_SESSION */, nullptr, +[](GObject*, GAsyncResult* res, gpointer d) {
        std::unique_ptr<Ctx> c(static_cast<Ctx*>(d));
        GError* err = nullptr;
        GDBusConnection* conn = g_bus_get_finish(res, &err);
        if (err) g_error_free(err);
        const bool alive = c->alive && c->alive->load();
        if (!conn) { if (alive && c->unavailable) c->unavailable(); return; }
        if (!alive) return;
        static bool subscribed = false;
        if (!subscribed) {
            subscribed = true;  // one subscription for the whole run: a click on a notice, and a notice that went away
            g_dbus_connection_signal_subscribe(conn, "org.freedesktop.Notifications", "org.freedesktop.Notifications", "ActionInvoked",
                "/org/freedesktop/Notifications", nullptr, 0,
                +[](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* params, gpointer) {
                    guint id = 0;
                    const gchar* key = nullptr;
                    g_variant_get(params, "(u&s)", &id, &key);
                    // [gaps] B91: "Open" / "Show in folder" buttons: only ids and keys we handed out are acted on, once
                    auto ait = notice_action_map().find(id);
                    if (ait != notice_action_map().end() && key && ui_gaps::notice_action_kind(key) != 0) {
                        std::function<void()> run;
                        for (const auto& a : ait->second) if (a.key == key) run = a.run;
                        notice_action_map().erase(ait);
                        notice_click_map().erase(id);
                        if (run && app_alive_flag() && app_alive_flag()->load()) run();
                        return;
                    }
                    auto it = notice_click_map().find(id);
                    if (it == notice_click_map().end()) return;
                    auto fn = std::move(it->second);
                    notice_click_map().erase(it);
                    if (key && std::string(key) == "default" && app_alive_flag() && app_alive_flag()->load() && fn) fn();
                }, nullptr, nullptr);
            g_dbus_connection_signal_subscribe(conn, "org.freedesktop.Notifications", "org.freedesktop.Notifications", "NotificationClosed",
                "/org/freedesktop/Notifications", nullptr, 0,
                +[](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant* params, gpointer) {
                    guint id = 0, reason = 0;
                    g_variant_get(params, "(uu)", &id, &reason);
                    notice_click_map().erase(id);
                    notice_action_map().erase(id);  // [gaps] B91
                }, nullptr, nullptr);
        }
        // [gaps] B91: "default" (a click on the notice) first, then key/label pairs of the buttons
        std::vector<const gchar*> action_strv;
        if (c->click) { action_strv.push_back("default"); action_strv.push_back(""); }
        for (const auto& a : c->actions) { action_strv.push_back(a.key.c_str()); action_strv.push_back(a.label.c_str()); }
        action_strv.push_back(nullptr);
        GVariantBuilder* hints = g_variant_builder_new(reinterpret_cast<const GVariantType*>("a{sv}"));
        g_variant_builder_add(hints, "{sv}", "desktop-entry", g_variant_new_string("perow"));
        GVariant* hints_v = g_variant_builder_end(hints);
        g_variant_builder_unref(hints);
        GVariant* args = g_variant_new("(susss@as@a{sv}i)", "PEROW", 0u, "perow", c->text.summary.c_str(), c->text.body.c_str(),
                                       g_variant_new_strv(action_strv.data(), static_cast<gssize>(action_strv.size() - 1)), hints_v, -1);
        auto* keep = c.release();
        g_dbus_connection_call(conn, "org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
            "Notify", args, reinterpret_cast<const GVariantType*>("(u)"), 0, 5000, nullptr,
            +[](GObject* src, GAsyncResult* r, gpointer d2) {
                std::unique_ptr<Ctx> k(static_cast<Ctx*>(d2));
                GError* e2 = nullptr;
                GVariant* reply = g_dbus_connection_call_finish(reinterpret_cast<GDBusConnection*>(src), r, &e2);
                if (e2) g_error_free(e2);
                const bool alive2 = k->alive && k->alive->load();
                if (!reply) { if (alive2 && k->unavailable) k->unavailable(); return; }
                guint id = 0;
                g_variant_get(reply, "(u)", &id);
                g_variant_unref(reply);
                if (alive2 && k->click && id) {
                    auto& m = notice_click_map();
                    if (m.size() >= 32) m.erase(m.begin());  // the oldest notice ids are the smallest
                    m[id] = std::move(k->click);
                }
                if (alive2 && !k->actions.empty() && id) {  // [gaps] B91
                    auto& am = notice_action_map();
                    if (am.size() >= 32) am.erase(am.begin());
                    am[id] = std::move(k->actions);
                }
            }, keep);
    }, ctx);
}

void BrowserApp::save_page_as() {
    if (!current_tab_ || !current_tab_->web_view || current_tab_->udp) return;
    const std::string url = current_tab_->uri;
    if (url.rfind("goudp://", 0) == 0 || url.rfind("go://", 0) == 0) { show_status_toast("This page cannot be saved."); return; }
    const std::string suggested = page_save_name(current_tab_->title, url, ".mhtml");
    const std::string picked = save_dialog_pick(window_, "Save page as", config_.download_folder(platform::downloads_dir()).string(), suggested);
    if (picked.empty()) return;
    struct Ctx { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; WebKitWebView* view; std::string file; };
    GFile* gf = g_file_new_for_path(picked.c_str());
    auto* c = new Ctx{this, app_alive_flag(), current_tab_->web_view, picked};
    g_object_ref(c->view);
    show_status_toast("Saving the page...", 2500);
    webkit_web_view_save_to_file(c->view, gf, 0 /* WEBKIT_SAVE_MODE_MHTML */, nullptr,
        [](GObject* src, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(d));
            GError* err = nullptr;
            const bool ok = webkit_web_view_save_to_file_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
            if (err) g_error_free(err);
            g_object_unref(ctx->view);
            if (!ctx->alive || !ctx->alive->load()) return;
            ctx->app->show_status_toast(ok ? "SAVED PAGE: " + ctx->file : std::string("The page could not be saved."), ok ? 6000 : 4500);
        }, c);
    g_object_unref(gf);
}

void BrowserApp::save_page_pdf() {
    if (!current_tab_ || !current_tab_->web_view || current_tab_->udp) return;
    const std::string url = current_tab_->uri;
    if (url.rfind("goudp://", 0) == 0 || url.rfind("go://", 0) == 0) { show_status_toast("This page cannot be saved."); return; }
    const std::string suggested = page_save_name(current_tab_->title, url, ".pdf");
    const std::string picked = save_dialog_pick(window_, "Save as PDF", config_.download_folder(platform::downloads_dir()).string(), suggested);
    if (picked.empty()) return;
    // GTK prints to a file only through its "Print to File" printer (its name is translated). If that printer cannot be found the job
    // would go to the default printer, so then the normal print dialog is shown instead (the user picks Print to File there).
    const std::string file_printer = g_dgettext("gtk30", "Print to File");
    struct Find { std::string want; bool found = false; } find{file_printer};
    gtk_enumerate_printers(+[](GtkPrinter* pr, gpointer d) -> gboolean {
        auto* f = static_cast<Find*>(d);
        const gchar* n = gtk_printer_get_name(pr);
        if (n && (f->want == n || std::string("Print to File") == n)) { f->found = true; f->want = n; return 1; }
        return 0;
    }, &find, nullptr, 1);
    WebKitPrintOperation* op = webkit_print_operation_new(current_tab_->web_view);
    GtkPrintSettings* ps = gtk_print_settings_new();
    gtk_print_settings_set(ps, "output-uri", path_to_file_uri(fs::path(picked)).c_str());
    gtk_print_settings_set(ps, "output-file-format", "pdf");
    gtk_print_settings_set(ps, "printer", find.found ? find.want.c_str() : "Print to File");
    webkit_print_operation_set_print_settings(op, ps);
    g_object_unref(ps);
    struct Ctx { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; std::string file; bool failed = false; };
    auto* ctx = new Ctx{this, app_alive_flag(), picked};
    auto destroy = +[](gpointer d, void*) { delete static_cast<Ctx*>(d); };
    // "failed" is followed by "finished"; the operation is released in "finished" (or here when the dialog is cancelled).
    g_signal_connect_data(op, "failed", reinterpret_cast<GCallback>(+[](WebKitPrintOperation*, GError*, gpointer d) {
        auto* c = static_cast<Ctx*>(d);
        c->failed = true;
        if (c->alive && c->alive->load()) c->app->show_status_toast("The PDF could not be saved.", 4500);
    }), ctx, destroy, 0);
    g_signal_connect_data(op, "finished", reinterpret_cast<GCallback>(+[](WebKitPrintOperation* o, gpointer d) {
        auto* c = static_cast<Ctx*>(d);
        if (!c->failed && c->alive && c->alive->load()) c->app->show_status_toast("SAVED PDF: " + c->file, 6000);
        g_object_unref(o);
    }), ctx, nullptr, 0);
    if (find.found) {
        show_status_toast("Saving the PDF...", 2500);
        webkit_print_operation_print(op);
    } else {
        // Without the file printer: the print dialog, with the file name already filled in (the user picks Print to File there).
        // [gaps] A65: say why the dialog appears; sending the job without it could reach a real printer (GTK falls back to one).
        show_status_toast("No \"Print to File\" printer found: choose it in the print dialog to save the PDF.", 7000);
        if (webkit_print_operation_run_dialog(op, reinterpret_cast<GtkWindow*>(window_)) == 1 /* RESPONSE_CANCEL */) g_object_unref(op);
    }
}

// ==================== PAGE SCREENSHOT ====================
// WebKit renders the snapshot itself, so it works for pages that are scrolled or partly off screen. The picture goes
// to the downloads folder as a PNG and, when it is not huge, onto the clipboard. The address is copied up front, so a
// tab that is closed while WebKit renders only makes the snapshot fail (shown as a toast), never touches freed memory.
void BrowserApp::take_screenshot(bool full) {
    if (!current_tab_ || !current_tab_->web_view || current_tab_->udp) return;
    const std::string url = current_tab_->uri;
    if (port::screenshot_blocked_for(url)) {
        show_status_toast("No screenshots of pages that show passwords or passkeys.");
        return;
    }
    struct Shot { BrowserApp* app; std::string url; };
    show_status_toast(full ? "Taking a screenshot of the whole page..." : "Taking a screenshot...", 2500);
    webkit_web_view_get_snapshot(
        current_tab_->web_view, full ? WEBKIT_SNAPSHOT_REGION_FULL_DOCUMENT : WEBKIT_SNAPSHOT_REGION_VISIBLE,
        WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Shot> shot(static_cast<Shot*>(d));
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            BrowserApp* app = shot->app;
            GError* err = nullptr;
            cairo_surface_t* surf = webkit_web_view_get_snapshot_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
            if (err) g_error_free(err);
            if (!surf) { app->show_status_toast("Screenshot failed: the page could not be captured."); return; }
            const int w = cairo_image_surface_get_width(surf), h = cairo_image_surface_get_height(surf);
            if (w <= 0 || h <= 0 || h > 32000) {
                cairo_surface_destroy(surf);
                app->show_status_toast(h > 32000 ? "Screenshot failed: the page is too tall. Use the visible-page screenshot." : "Screenshot failed: the page is empty.");
                return;
            }
            std::time_t now = std::time(nullptr);
            std::tm tmv{};
            platform::local_time_safe(now, tmv);
            const fs::path dest = port::unique_download_path(app->config_.download_folder(platform::downloads_dir()),
                                                             port::screenshot_file_name(shot->url, tmv));
            const bool saved = cairo_surface_write_to_png(surf, dest.string().c_str()) == 0;
            if (saved && h <= 8000) {
                // The pixbuf is a full copy of the picture, so very tall pages stay file-only.
                if (GdkPixbuf* pb = gdk_pixbuf_get_from_surface(surf, 0, 0, w, h)) {
                    if (GtkClipboard* cb = gtk_clipboard_get(gdk_atom_intern("CLIPBOARD", 0))) gtk_clipboard_set_image(cb, pb);
                    g_object_unref(pb);
                }
            }
            cairo_surface_destroy(surf);
            if (saved) app->show_status_toast("Screenshot saved: " + dest.filename().string());
            else app->show_status_toast("Screenshot failed: could not write " + dest.string());
        },
        new Shot{this, url});
}

// ==================== READING LIST ====================
void BrowserApp::save_current_to_reading_list() {
    if (!current_tab_ || current_tab_->uri.empty()) return;
    if (current_tab_->isolated || current_tab_->tor_enabled || config_.tor_whole_browser) {
        show_status_toast("The reading list is not used in Tor and isolated tabs.");
        return;
    }
    const auto added_result = reading_.add(current_tab_->uri, current_tab_->title);
    for (const std::string& gone : reading_.take_evicted_offline_paths())
        delete_offline_copy((fs::path(bookmarks_.storage_dir()) / "reading_offline").string(), gone);
    switch (added_result) {
        case ReadingList::AddResult::Added: {
            show_status_toast("Saved to reading list");
            // [data] A47: count the words of the page being saved (a small script in that tab, pages over 5 MB of text are
            // not counted) so the reading page can say "N min read". Nothing is sent anywhere.
            if (current_tab_->web_view && !current_tab_->udp && !current_tab_->reader_mode) {
                const std::string saved_url = current_tab_->uri;
                const gchar* view_uri0 = webkit_web_view_get_uri(current_tab_->web_view);
                const std::string view_uri = view_uri0 ? view_uri0 : "";
                eval_js_text(current_tab_->web_view, ui_data::word_count_js(), [this, saved_url, view_uri](WebKitWebView* v, bool has, std::string text) {
                    if (!has) return;
                    const gchar* now_uri = webkit_web_view_get_uri(v);
                    if (!now_uri || view_uri != now_uri) return;  // the tab moved on: that count is for another page
                    const int words = ui_data::reading_words_clamped(std::strtod(text.c_str(), nullptr));
                    if (words > 0) reading_.set_words(saved_url, words);
                });
            }
            break;
        }
        case ReadingList::AddResult::Already: show_status_toast("Already in reading list"); break;
        case ReadingList::AddResult::Full: show_status_toast("Reading list is full (500). Remove some items first."); break;
        case ReadingList::AddResult::Rejected: show_status_toast("Only web pages (http or https) can go on the reading list."); break;
    }
}

void BrowserApp::open_reading_list() { open_tab("perow://reading/", true); }

// ==================== DOWNLOADS BUTTON, ACCOUNT SYNC AND UPDATE CHECK ====================
void BrowserApp::update_downloads_button() {
    if (!downloads_btn_) return;
    size_t active_cnt = 0;
    for (const auto& d : downloads_) {
        if (d.status == "downloading") ++active_cnt;
    }
    GtkStyleContext* sc = gtk_widget_get_style_context(downloads_btn_);
    auto* badge = static_cast<GtkWidget*>(g_object_get_data(downloads_btn_, "badge"));
    std::string tip = "Downloads (Ctrl+J)";
    if (active_cnt > 0) {
        gtk_style_context_add_class(sc, "dl-active");
        if (badge) { gtk_label_set_text(reinterpret_cast<GtkLabel*>(badge), std::to_string(active_cnt).c_str()); gtk_widget_show(badge); }
        tip += ": " + std::to_string(active_cnt) + " in progress";
    } else {
        gtk_style_context_remove_class(sc, "dl-active");
        if (badge) gtk_widget_hide(badge);
        if (!downloads_.empty()) tip += ": " + std::to_string(downloads_.size()) + " total";
    }
    gtk_widget_set_tooltip_text(downloads_btn_, tip.c_str());
    // Hidden until the first download exists; the narrow-window and minimal-toolbar rules still win.
    const bool room = homebar_fit_tier_ < 2 && config_.beta.get(beta::kToolbar) != "minimal";
    if (!downloads_.empty() && room) {
        // [fix2] 3: the button is no_show_all, so the window's show_all skipped its children (icon box): show them with it.
        if (GtkWidget* ic = static_cast<GtkWidget*>(g_object_get_data(downloads_btn_, "icon"))) {
            if (GtkWidget* box = gtk_widget_get_parent(ic)) gtk_widget_show(box);
            gtk_widget_show(ic);
        }
        gtk_widget_show(downloads_btn_);
    } else gtk_widget_hide(downloads_btn_);
}

void BrowserApp::sync_account_to_project_origins(WebKitWebView* view) {
    if (!account_.is_signed_in()) return;
    const std::string allowed_origin = origin_of_url(account_.api_origin.empty() ? "https://horeyeus.com" : account_.api_origin);
    std::string script =
        "(function(){try{"
        "localStorage.setItem('horeyeus_comm_token'," + ExtensionsManager::js_string_literal(account_.token) + ");"
        "window.__HOREYEUS_ACCOUNT__={signedIn:true,username:" + ExtensionsManager::js_string_literal(account_.username) + ",karma:" + std::to_string(account_.karma) + "};"
        "window.dispatchEvent(new CustomEvent('horeyeus-account-change',{detail:window.__HOREYEUS_ACCOUNT__}));"
        "}catch(_){}})();";
    auto apply_one = [&](WebKitWebView* wv) {
        if (!wv) return;
        const char* u = webkit_web_view_get_uri(wv);
        if (!u) return;
        std::string org = origin_of_url(u);
        if (org == allowed_origin || std::string(u).rfind("perow://", 0) == 0) {
            webkit_web_view_evaluate_javascript(wv, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        }
    };
    if (view) apply_one(view);
    else for (const auto& t : tabs_) apply_one(t->web_view);
}

void BrowserApp::check_for_updates_now() {
    const fs::path launcher = find_program(platform::executable_dir(), kLauncherNames);
    if (launcher.empty()) {
        debuglog::log("update", "launcher binary not found");
        show_status_toast("Check for updates on https://horeyeus.com (launcher binary not colocated).", 6000);
        return;
    }
    show_status_toast("Checking & downloading PEROW updates...", 3000);
#if !defined(_WIN32)
    auto alive = app_alive_flag();
    std::string lpath = launcher.string();
    std::string murl = config_.update_manifest_url;
    std::thread([this, alive, lpath, murl]() {
        std::string out_msg = "PEROW is up to date.";
        int pipefd[2]{-1, -1};
        if (::pipe(pipefd) == 0) {
            pid_t pid = ::fork();
            if (pid == 0) {
                ::close(pipefd[0]);
                ::dup2(pipefd[1], STDOUT_FILENO);
                ::dup2(pipefd[1], STDERR_FILENO);
                ::close(pipefd[1]);
                char* argv[] = {
                    const_cast<char*>(lpath.c_str()),
                    const_cast<char*>("--update-only"),
                    const_cast<char*>("--manifest-url"),
                    const_cast<char*>(murl.c_str()),
                    nullptr
                };
                ::execv(lpath.c_str(), argv);
                ::_exit(127);
            } else if (pid > 0) {
                ::close(pipefd[1]);
                std::string captured;
                char buf[512];
                ssize_t n = 0;
                while ((n = ::read(pipefd[0], buf, sizeof(buf))) > 0) {
                    captured.append(buf, static_cast<size_t>(n));
                    if (captured.size() > 1024) break;
                }
                ::close(pipefd[0]);
                int st = 0;
                ::waitpid(pid, &st, 0);
                captured = trim_ws(strip_ctrl_chars(captured));
                if (!captured.empty()) out_msg = captured;
            } else {
                ::close(pipefd[0]);
                ::close(pipefd[1]);
            }
        }
        struct UiMsg { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; std::string msg; };
        g_idle_add(+[](gpointer d) -> gboolean {
            std::unique_ptr<UiMsg> m(static_cast<UiMsg*>(d));
            if (m->alive && m->alive->load()) m->app->show_status_toast(m->msg, 7500);
            return 0;
        }, new UiMsg{this, alive, out_msg});
    }).detach();
#endif
}

// ==================== THREE-DOTS MENU AND EXTENSIONS POPOVER ====================
void BrowserApp::open_three_dots_menu() {
    if (!menu_popover_ || !menu_box_) return;
    rebuild_three_dots_menu();
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(menu_popover_));
}

// Puzzle-piece button: a small popover with every installed extension and an on/off switch (the same
// ExtensionsManager::set_enabled path the extensions page uses), then a "Manage extensions" row.
void BrowserApp::open_extensions_popover() {
    if (!extensions_btn_) return;
    if (extensions_popover_) { gtk_widget_destroy(extensions_popover_); extensions_popover_ = nullptr; }
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    const gint width = static_cast<gint>(std::lround(320 * sc));
    extensions_popover_ = gtk_popover_new(extensions_btn_);
    gtk_style_context_add_class(gtk_widget_get_style_context(extensions_popover_), "menu-popover");
    gtk_popover_set_position(reinterpret_cast<GtkPopover*>(extensions_popover_), GTK_POS_BOTTOM);
    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(outer, 6);
    gtk_widget_set_margin_end(outer, 6);
    gtk_widget_set_margin_top(outer, 6);
    gtk_widget_set_margin_bottom(outer, 6);
    GtkWidget* title = gtk_label_new("Extensions");
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "menu-group-lbl");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(title), 0.0f);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(outer), title, 0, 1, 0);

    GtkWidget* list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(list, width, -1);
    struct ExtSw { BrowserApp* app; std::string id; };
    const auto& exts = extensions_.all();
    if (exts.empty()) {
        GtkWidget* empty = gtk_label_new("No extensions installed");
        gtk_style_context_add_class(gtk_widget_get_style_context(empty), "menu-key");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(empty), 0.0f);
        gtk_widget_set_margin_start(empty, 10);
        gtk_widget_set_margin_end(empty, 10);
        gtk_widget_set_margin_top(empty, 8);
        gtk_widget_set_margin_bottom(empty, 8);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(list), empty, 0, 1, 0);
    }
    for (const auto& ex : exts) {
        GtkWidget* b = gtk_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "menu-row");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget* lbl = gtk_label_new((ex.name.empty() ? ex.id : ex.name).c_str());
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 30);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 1, 1, 0);
        GtkWidget* sw = gtk_switch_new();
        gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
        gtk_switch_set_active(reinterpret_cast<GtkSwitch*>(sw), ex.enabled ? 1 : 0);  // before connecting: no callback
        g_signal_connect_data(sw, "notify::active", reinterpret_cast<GCallback>(+[](gpointer swp, gpointer, gpointer d) {
            auto* e = static_cast<ExtSw*>(d);
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            BrowserApp* app = e->app;
            const HoreyeusExtension* cur = app->extensions_.find(e->id);
            if (!cur) return;
            const bool want = gtk_switch_get_active(reinterpret_cast<GtkSwitch*>(swp));
            if (cur->enabled == want) return;
            if (!app->extensions_.set_enabled(e->id, want)) { app->show_status_toast("Extension save failed"); return; }
            app->rebuild_user_scripts();
            if (const HoreyeusExtension* up = app->extensions_.find(e->id)) app->apply_extension_live_to_all_tabs(*up);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("perow://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("perow://extensions", 0) == 0))
                app->load_uri_in_tab(app->current_tab_, "perow://extensions/");
        }), new ExtSw{this, ex.id}, +[](gpointer d, void*) { delete static_cast<ExtSw*>(d); }, 0);
        gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), sw, 0, 0, 0);
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
        // Clicking the row (not the switch itself) flips the switch.
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            GtkWidget* s = static_cast<GtkWidget*>(d);
            gtk_switch_set_active(reinterpret_cast<GtkSwitch*>(s), !gtk_switch_get_active(reinterpret_cast<GtkSwitch*>(s)));
        }), sw, nullptr, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(list), b, 0, 1, 0);
    }
    GtkWidget* scroller = gtk_scrolled_window_new(nullptr, nullptr);
    auto* ssw = reinterpret_cast<GtkScrolledWindow*>(scroller);
    gtk_scrolled_window_set_policy(ssw, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_width(ssw, width);
    gtk_scrolled_window_set_max_content_width(ssw, width);
    gtk_scrolled_window_set_propagate_natural_height(ssw, 1);
    gtk_scrolled_window_set_max_content_height(ssw, static_cast<gint>(std::lround(360 * sc)));
    gtk_container_add(reinterpret_cast<GtkContainer*>(scroller), list);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(outer), scroller, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(outer), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), 0, 0, 4);

    GtkWidget* manage = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(manage), "menu-row");
    GtkWidget* mrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget* mic = gtk_icons::make("sliders", false, 18);
    gtk_style_context_add_class(gtk_widget_get_style_context(mic), "icon-sm");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(mrow), mic, 0, 0, 0);
    GtkWidget* mlbl = gtk_label_new("Manage extensions");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(mlbl), 0.0f);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(mrow), mlbl, 1, 1, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(manage), mrow);
    horeyeus_signal_connect(manage, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        if (app->extensions_popover_) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(app->extensions_popover_));
        app->open_settings("extensions");
    }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(outer), manage, 0, 1, 0);

    gtk_container_add(reinterpret_cast<GtkContainer*>(extensions_popover_), outer);
    gtk_widget_show_all(outer);
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(extensions_popover_));
}

namespace {

// Runs `fn` on the next idle turn of the main loop, unless the app is gone by then. Used where a popover must be
// closed before the action it started (so focus and grabs have settled).
void defer_ui(std::function<void()> fn) {
    g_idle_add(+[](gpointer d) -> gboolean {
        std::unique_ptr<std::function<void()>> f(static_cast<std::function<void()>*>(d));
        if (app_alive_flag() && app_alive_flag()->load()) (*f)();
        return 0;
    }, new std::function<void()>(std::move(fn)));
}

// Menu entry fields travel inside MenuEntry::label (the header is shared and stays untouched):
// "label \x1f shortcut-or-value \x1f icon \x1f kind", kind = "" plain row, "s" on/off switch, "c" check mark.
std::string menu_entry(const std::string& label, const std::string& key = "", const char* icon = "", const char* kind = "") {
    return label + '\x1f' + key + '\x1f' + icon + '\x1f' + kind;
}

struct MenuParts { std::string label, key, icon, kind; };

MenuParts menu_parts(const std::string& enc) {
    MenuParts p;
    std::string* fields[4] = {&p.label, &p.key, &p.icon, &p.kind};
    size_t start = 0;
    for (int i = 0; i < 4; ++i) {
        const size_t sep = (i == 3) ? std::string::npos : enc.find('\x1f', start);
        *fields[i] = enc.substr(start, sep == std::string::npos ? std::string::npos : sep - start);
        if (sep == std::string::npos) break;
        start = sep + 1;
    }
    return p;
}

}  // namespace

void BrowserApp::rebuild_three_dots_menu() {
    if (!menu_box_) return;
    clear_container(menu_box_);
    menu_cats_.clear();
    menu_cat_btns_.clear();
    menu_items_box_ = nullptr;

    auto cat = [&](const char* title) { menu_cats_.push_back({title, {}}); };
    auto add = [&](const std::string& enc, bool active, std::function<void()> fn) {
        menu_cats_.back().second.push_back({enc, active, std::move(fn)});
    };
    // Current shortcut for an action, shown right-aligned in its own label (follows Settings > Shortcuts).
    auto key = [&](const char* action) {
        const auto list = keymap_.combos(action);
        return list.empty() ? std::string() : keybinds::display(list.front());
    };
    const std::string cur_host = current_tab_ ? PrivacyManager::extract_site_host(current_tab_->uri) : "";

    cat("New");
    add(menu_entry("New tab", key("new_tab"), "plus"), false, [this]() { open_tab(config_.new_tab_url(), true); });
    add(menu_entry("New Window", key("new_window"), "plus"), false, [this]() { run_action("new_window"); });
    add(menu_entry("New isolated tab", key("new_iso_tab"), "shield"), false, [this]() { open_tab("perow://home/", true, true, false); });
    add(menu_entry("New Tor tab", key("new_tor_tab"), "globe"), false, [this]() { open_tab("perow://home/", true, true, true); });
    add(menu_entry("Reopen closed tab", key("reopen_tab"), "rotate-cw"), false, [this]() { reopen_closed_tab(); });
    add(menu_entry("Reopen closed window", key("reopen_window"), "rotate-cw"), false, [this]() { run_action("reopen_window"); });
    add(menu_entry("Recently closed", key("recently_closed"), "clock"), false, [this]() { open_tab("perow://recently-closed/", true); });

    cat("Tabs");
    add(menu_entry("Tab switcher", key("tab_switcher"), "layout-grid"), false, [this]() { open_tab_switcher(); });
    add(menu_entry("All open tabs", key("tabs_page"), "layout-grid"), false, [this]() { show_tabs_page(this, tabs_); });
    add(menu_entry("Duplicate tab", key("duplicate_tab"), "copy"), false, [this]() { duplicate_current_tab(); });
    add(menu_entry("Split screen", key("split"), "layout-grid", "s"), split_tab_ != nullptr, [this]() { toggle_split_screen(); });
    const bool is_muted = current_tab_ && current_tab_->muted;
    add(menu_entry("Mute tab", key("mute"), "", "s"), is_muted, [this]() { toggle_mute_current_tab(); });
    add(menu_entry("Close tab", key("close_tab"), "x"), false, [this]() { close_current_tab_guarded(); });

    cat("Page");
    if (config_.beta.get(beta::kToolbar) == "minimal" || homebar_fit_tier_ > 0) {
        // Minimal toolbar or a narrow window: every button hidden from the bar stays one click away here.
        add(menu_entry("Forward", key("forward"), "arrow-right"), false, [this]() { on_forward_clicked(nullptr, this); });
        add(menu_entry("Home", key("home"), "house"), false, [this]() { navigate_active("perow://home/"); });
        if (config_.vim_mode_enabled) {
            const bool cmd_on = cmd_bar_ && gtk_widget_is_visible(cmd_bar_);
            add(menu_entry("Command bar", "", "terminal", "s"), cmd_on, [this]() { on_cmd_btn_clicked(nullptr, this); });
        }
    }
    const bool bm_on = current_tab_ && bookmarks_.find_equivalent(current_tab_->uri) != nullptr;
    add(menu_entry(bm_on ? "Edit bookmark" : "Bookmark this page", key("bookmark"), "bookmark"), false, [this]() { toggle_bookmark_current_page(); });
    // "Stay signed in": the switch of the open website; otherwise the reason why there is none.
    const bool keep_tor = config_.tor_whole_browser || (current_tab_ && current_tab_->tor_enabled);
    const bool keep_iso = current_tab_ && current_tab_->isolated;
    const std::string keep_site = keep_tor || keep_iso ? std::string() : site_modes::base_domain(cur_host);
    const std::string keep_label = keep_tor ? "Stay signed in (not while Tor is on)"
                                 : keep_iso ? "Stay signed in (not in isolated tabs)"
                                 : keep_site.empty() ? "Stay signed in (open a website first)"
                                                     : "Stay signed in on " + keep_site;
    add(menu_entry(keep_label, "", "lock", "s"), !keep_site.empty() && gtk_kept::is_on(config_, privacy_, keep_site),
        [this]() { toggle_save_current_site(); });
    const bool is_reader = current_tab_ && current_tab_->reader_mode;
    add(menu_entry("View page source", key("view_source"), "code"), false, [this]() { run_action("view_source"); });
    add(menu_entry("Page info", key("page_info"), "shield"), false, [this]() { run_action("page_info"); });
    add(menu_entry("Reader mode", key("reader"), "book-open", "s"), is_reader, [this]() { toggle_reader_mode(); });
    add(menu_entry("Save to reading list", key("read_later"), "list-plus"), false, [this]() { save_current_to_reading_list(); });
    add(menu_entry("Find in page", key("find"), "search"), false, [this]() { open_find_bar(); });
    add(menu_entry("Quick find", key("palette"), "search"), false, [this]() { defer_ui([this]() { toggle_palette(); }); });
    add(menu_entry("Full screen", "F11"), false, [this]() { toggle_browser_fullscreen(); });
    add(menu_entry("Zoom in", key("zoom_in"), "zoom-in"), false, [this]() { adjust_zoom(0.1, false); });
    add(menu_entry("Zoom out", key("zoom_out")), false, [this]() { adjust_zoom(-0.1, false); });
    add(menu_entry("Reset zoom", key("zoom_reset")), false, [this]() { adjust_zoom(0.0, true); });
    add(menu_entry("Zoom text only", "", "", "s"), g_zoom_text_only, [this]() { run_action("zoom_text_only"); });  // [keys] A87
    add(menu_entry("Print or save as PDF", key("print"), "printer"), false, [this]() { print_current_page(); });
    add(menu_entry("Save page as\xE2\x80\xA6", key("save_page")), false, [this]() { save_page_as(); });
    add(menu_entry("Save as PDF\xE2\x80\xA6", key("save_pdf")), false, [this]() { save_page_pdf(); });
    if (current_tab_ && !current_tab_->udp && !current_tab_->isolated && !current_tab_->tor_enabled && !config_.tor_whole_browser &&
        is_web_uri(current_tab_->uri) && !SitePrefs::host_of(current_tab_->uri).empty()) {
        // [save] A86: autoplay per site (the same switch as in Site settings); a blocked site needs a click before media plays.
        const std::string host = SitePrefs::host_of(current_tab_->uri);
        const bool blocked = g_site_prefs.permission(host, "autoplay") == Perm::Block;
        add(menu_entry(blocked ? "Allow autoplay on this site" : "Block autoplay on this site"), false, [this, host, blocked]() {
            g_site_prefs.set_permission(host, "autoplay", blocked ? Perm::Allow : Perm::Block);  // [gaps] A86: Allow, not Ask: autoplay has no Ask
            site_prefs_save();
            for (const auto& t : tabs_) {
                if (!t->web_view || t->udp || t->isolated || t->tor_enabled || SitePrefs::host_of(t->uri) != host) continue;
                apply_site_view_settings(t->web_view, t->uri, false, false, build_user_agent(), config_.allow_popups);
            }
            show_status_toast(blocked ? "Autoplay allowed on " + host : "Autoplay blocked on " + host + " (media starts after a click; reload the page)", 4500);
        });
    }
    add(menu_entry("Screenshot\xE2\x80\xA6", key("screenshot_full"), "camera"), false, [this]() { take_screenshot(true); });
    add(menu_entry("Share page\xE2\x80\xA6", "", "share"), false, [this]() { share_current_url(); });
    if (config_.password_manager_enabled) {
        // Password fill is user-initiated only; several accounts for this host get one item each.
        std::vector<VaultEntry> fills;
        if (current_tab_ && vault_ && vault_->unlocked() && current_tab_->uri.rfind("https://", 0) == 0)
            fills = vault_->for_host(Vault::normalize_host(current_tab_->uri));
        if (fills.size() < 2) {
            add(menu_entry("Fill password on this page", "", "key"), false, [this]() { fill_password(""); });
        } else {
            for (const auto& e : fills) {
                add(menu_entry("Fill password: " + (e.username.empty() ? std::string("(no username)") : passkeys::sanitize_display_text(e.username, 40)), "", "key"),
                    false, [this, id = e.id]() { fill_password(id); });
            }
        }
        Vault::wipe(fills);
    }

    if (config_.autofill_enabled && !config_.autofill_profile.empty() && current_tab_ && is_web_uri(current_tab_->uri))
        add(menu_entry("Fill address form", "", "file-text"), false, [this]() { run_action("fill_address"); });
    add(menu_entry("Save page for offline reading", ""), false, [this]() { run_action("save_offline"); });
    add(menu_entry("Hide an element on this page", key("hide_element")), false, [this]() { run_action("hide_element"); });
    add(menu_entry("Copy link to selected text", key("copy_text_link"), "copy"), false, [this]() { run_action("copy_text_link"); });
    add(menu_entry("Print selection", key("print_selection"), "printer"), false, [this]() { run_action("print_selection"); });
    add(menu_entry("Copy page as Markdown", key("copy_markdown"), "copy"), false, [this]() { run_action("copy_markdown"); });
    add(menu_entry("Add search keyword from the focused search box", key("add_search_keyword")), false, [this]() { run_action("add_search_keyword"); });

    cat("Library");
    add(menu_entry("Bookmarks", key("bookmarks_page"), "bookmark"), false, [this]() { open_tab("perow://bookmarks/", true); });
    add(menu_entry("Reading list", key("reading_list"), "book-open"), false, [this]() { open_reading_list(); });
    add(menu_entry("History", key("history"), "clock"), false, [this]() { open_history_page(); });
    add(menu_entry("Downloads", key("downloads"), "download"), false, [this]() { open_downloads_page(); });
    add(menu_entry("Notes", key("notes"), "file-text"), false, [this]() { open_tab("perow://notes/", true); });
    add(menu_entry("Extensions", "", "layout-grid"), false, [this]() { open_tab("perow://extensions/", true); });
    add(menu_entry("Extensions and themes market"), false, [this]() { open_tab("perow://market/", true); });
    add(menu_entry("Forum"), false, [this]() { open_tab("perow://forum/", true); });
    add(menu_entry("PEROW AI", key("ai_panel"), "sparkles"), false, [this]() { open_ai_panel(); });
    add(menu_entry("Passkeys", "", "key"), false, [this]() { open_tab("perow://passkeys/", true); });
    if (config_.password_manager_enabled)
        add(menu_entry("Passwords", "", "lock"), false, [this]() { open_tab("perow://passwords/", true); });
    add(menu_entry("Open file\xE2\x80\xA6", key("open_file"), "file-text"), false, [this]() { open_file_dialog(); });
    add(menu_entry(account_.is_signed_in() ? ("Account (@" + account_.username + ")") : "Account (sign in)"), false,
        [this]() { open_settings("account"); });

    cat("Privacy");
    add(menu_entry("Tor for the whole browser", "", "globe", "s"), config_.tor_whole_browser, [this]() { toggle_tor_whole_browser(); });
    add(menu_entry("Isolate every new tab", "", "shield", "s"), config_.isolate_tabs, [this]() { toggle_tab_isolation_mode(); });
    add(menu_entry("JavaScript blocker", "", "terminal", "s"), config_.js_blocker_enabled, [this]() { toggle_js_blocker(); });
    const bool panel_on = privacy_panel_ && gtk_widget_is_visible(privacy_panel_);
    add(menu_entry("Privacy panel", "", "shield", "s"), panel_on, [this]() { toggle_privacy_panel(); });
    add(menu_entry("Site modes (isolated, Tor, standard)\xE2\x80\xA6"), false, [this]() { open_settings("privacy"); });
    add(menu_entry("Site settings (zoom, permissions, user agent)", "", "sliders"), false, [this]() { open_tab("perow://site-settings/", true); });
    add(menu_entry("Cookie manager"), false, [this]() { open_tab("perow://cookies/", true); });
    add(menu_entry("Privacy report"), false, [this]() { open_tab("perow://privacy-report/", true); });  // [data] A61
    add(menu_entry("Forget this site" + std::string(cur_host.empty() ? " (open a site first)" : (": " + cur_host)), "", "trash"), false,
        [this]() { if (current_tab_) forget_site_for_tab(current_tab_); });  // [data] A49
    add(menu_entry("Delete browsing data\xE2\x80\xA6", key("clear_data"), "trash"), false, [this]() { run_action("clear_data"); });

    cat("Appearance");
    add(menu_entry("Themes and corners", "", "contrast"), false, [this]() { open_settings("appearance"); });
    for (const auto& id : config_.beta.installed) {
        const bool on = config_.beta.preset == id || (id == "classic" && !config_.beta.active());
        add(menu_entry(reskin::display_name(id), "", "", "c"), on, [this, id]() { switch_reskin(id); });
    }
    add(menu_entry("Choose reskins\xE2\x80\xA6"), false, [this]() {
        for (const auto& t : tabs_) {
            if (t->uri.rfind("perow://reskins", 0) == 0) { select_tab(t.get()); load_uri_in_tab(t.get(), "perow://reskins/"); return; }
        }
        open_tab("perow://reskins/", true);
    });
    const int scale_pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
    add(menu_entry("Interface size", std::to_string(scale_pct) + "%"), false, [this]() { on_scale_btn_clicked(nullptr, this); });
    add(menu_entry("Language"), false, [this]() { open_settings("general"); });
    if (beta::dev_enabled()) add(menu_entry("Developer beta layouts", "", "", "s"), config_.beta.active(), [this]() { open_settings("beta"); });

    cat("Settings and help");
    add(menu_entry("All settings", key("settings"), "sliders"), false, [this]() { open_settings("general"); });
    add(menu_entry("Set up PEROW", "", "sliders"), false, [this]() { open_tab("perow://onboarding/", true); });
    add(menu_entry("View or edit config"), false, [this]() { open_settings("advanced"); });
    add(menu_entry("Extensions (.pext)"), false, [this]() { open_settings("extensions"); });
    add(menu_entry("Check for updates", "", "rotate-cw"), false, [this]() { check_for_updates_now(); });
    add(menu_entry("Saved sessions"), false, [this]() { open_tab("perow://sessions/", true); });
    // [gaps] A59: "Restore previous session" opens the newest autosave (written only while "Reopen tabs from last time" is on).
    if (last_autosave(sessions_dir())) {
        add(menu_entry("Restore previous session"), false, [this]() {
            const auto prev = last_autosave(sessions_dir());
            if (!prev) { show_status_toast("No previous session saved.", 3500); return; }
            size_t opened = 0;
            life_lazy_open_ = true;  // [life] A76: opened in the background, each tab loads when first selected
            for (const auto& st : *prev) {
                if (opened >= 100) break;
                if (!session_url_ok(st.url)) continue;
                BrowserTab* nt = open_tab(st.url, false);
                if (nt && st.pinned) set_tab_pinned(nt, true, false);
                ++opened;
            }
            life_lazy_open_ = false;
            if (opened) show_status_toast("Restored previous session (" + std::to_string(opened) + " tabs)", 4000);
            else show_status_toast("The previous session has no tabs to open.", 3500);
        });
    }
    add(menu_entry("Keyboard shortcuts"), false, [this]() { open_tab("perow://shortcuts/", true); });
    add(menu_entry("Documentation", "", "circle-help"), false, [this]() { open_tab("https://horeyeus.com/#docs", true); });
    add(menu_entry("Contact and support"), false, [this]() { open_tab("https://horeyeus.com/contact.html", true); });
    add(menu_entry("Developer tools", key("devtools"), "terminal"), false, [this]() { execute_command("devtools"); });
    add(menu_entry(std::string("About PEROW ") + updater::kHorEyeUsVersion), false, [this]() {
        for (const auto& t : tabs_) {
            if (t->uri.rfind("perow://about", 0) == 0) { select_tab(t.get()); return; }
        }
        open_tab("perow://about/", true);
    });

    render_menu_items();
}

// The two-level category navigation is gone: one scrollable list with a small header per group.
void BrowserApp::select_menu_category(size_t index) {
    menu_cat_index_ = index;
}

void BrowserApp::render_menu_items() {
    if (!menu_box_) return;
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    const gint width = static_cast<gint>(std::lround(320 * sc));
    GtkWidget* list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    menu_items_box_ = list;
    struct ItemAct { BrowserApp* app; size_t cat; size_t item; };
    auto run_item = [](ItemAct* a) {
        BrowserApp* app = a->app;
        if (a->cat >= app->menu_cats_.size() || a->item >= app->menu_cats_[a->cat].second.size()) return;
        std::function<void()> fn = app->menu_cats_[a->cat].second[a->item].fn;  // copy: the menu may be rebuilt
        if (app->menu_popover_) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(app->menu_popover_));
        if (fn) fn();
    };
    static auto run_item_static = run_item;  // captureless: usable from the C callbacks below
    for (size_t c = 0; c < menu_cats_.size(); ++c) {
        const auto& items = menu_cats_[c].second;
        if (items.empty()) continue;
        GtkWidget* title = gtk_label_new(menu_cats_[c].first.c_str());
        gtk_style_context_add_class(gtk_widget_get_style_context(title), "menu-group-lbl");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(title), 0.0f);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(list), title, 0, 1, 0);
        for (size_t i = 0; i < items.size(); ++i) {
            const MenuParts mp = menu_parts(items[i].label);
            GtkWidget* b = gtk_button_new();
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "menu-row");
            GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
            // 18px icon slot (blank spacer when the row has no icon) keeps every label aligned.
            if (!mp.icon.empty()) {
                GtkWidget* ic = gtk_icons::make(mp.icon.c_str(), false, 18);
                gtk_style_context_add_class(gtk_widget_get_style_context(ic), "icon-sm");
                gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), ic, 0, 0, 0);
            } else {
                GtkWidget* sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
                gtk_widget_set_size_request(sp, 18, 18);
                gtk_style_context_add_class(gtk_widget_get_style_context(sp), "icon-sm");
                gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), sp, 0, 0, 0);
            }
            GtkWidget* lbl = gtk_label_new(mp.label.c_str());
            gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
            gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);
            gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 30);
            gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 1, 1, 0);
            if (mp.kind == "s") {
                GtkWidget* sw = gtk_switch_new();
                gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
                gtk_switch_set_active(reinterpret_cast<GtkSwitch*>(sw), items[i].active ? 1 : 0);  // before connecting: no callback
                g_signal_connect_data(sw, "notify::active", reinterpret_cast<GCallback>(+[](gpointer, gpointer, gpointer d) {
                    run_item_static(static_cast<ItemAct*>(d));
                }), new ItemAct{this, c, i}, +[](gpointer d, void*) { delete static_cast<ItemAct*>(d); }, 0);
                gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), sw, 0, 0, 0);
            } else if (mp.kind == "c") {
                GtkWidget* ck = gtk_icons::make("check", false, 18);
                gtk_style_context_add_class(gtk_widget_get_style_context(ck), "icon-sm");
                if (!items[i].active) gtk_widget_set_opacity(ck, 0.0);
                gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), ck, 0, 0, 0);
            } else if (!mp.key.empty()) {
                GtkWidget* kl = gtk_label_new(mp.key.c_str());
                gtk_style_context_add_class(gtk_widget_get_style_context(kl), "menu-key");
                gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(kl), 1.0f);
                gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), kl, 0, 0, 0);
            }
            gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
            g_signal_connect_data(
                b, "clicked",
                reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) { run_item_static(static_cast<ItemAct*>(d)); }),
                new ItemAct{this, c, i}, +[](gpointer d, void*) { delete static_cast<ItemAct*>(d); }, 0);
            gtk_box_pack_start(reinterpret_cast<GtkBox*>(list), b, 0, 1, 0);
        }
    }
    GtkWidget* scroller = gtk_scrolled_window_new(nullptr, nullptr);
    auto* sw = reinterpret_cast<GtkScrolledWindow*>(scroller);
    gtk_scrolled_window_set_policy(sw, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_width(sw, width);
    gtk_scrolled_window_set_max_content_width(sw, width);
    gtk_scrolled_window_set_propagate_natural_height(sw, 1);
    gtk_scrolled_window_set_max_content_height(sw, static_cast<gint>(std::lround(540 * sc)));
    gtk_widget_set_size_request(list, width, -1);
    gtk_container_add(reinterpret_cast<GtkContainer*>(scroller), list);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(menu_box_), scroller, 1, 1, 0);
    gtk_widget_show_all(menu_box_);
}

// ==================== TAB CONTEXT MENU AND EXTENSION PROMPT ====================

bool BrowserApp::tab_alive(BrowserTab* tab) const {
    if (tab && tab == ai_panel_tab_.get()) return true;  // the AI panel's holder lives outside tabs_
    for (const auto& t : tabs_) if (t.get() == tab) return true;
    return false;
}

void BrowserApp::rename_tab(BrowserTab* tab) {
    if (!tab_alive(tab) || !tab->tab_btn) return;
    GtkWidget* pop = gtk_popover_new(tab->tab_btn);
    gtk_style_context_add_class(gtk_widget_get_style_context(pop), "menu-popover");
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(entry), tab->custom_title.empty() ? tab->title.c_str() : tab->custom_title.c_str());
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(entry), "Tab name (empty = page title)");
    gtk_entry_set_width_chars(reinterpret_cast<GtkEntry*>(entry), 28);
    gtk_entry_set_max_length(reinterpret_cast<GtkEntry*>(entry), 80);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), entry, 1, 1, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(pop), box);
    // [fix2] 5: one commit function; "activate" and an explicit Return / KP_Enter key press both call it, and it runs once.
    struct Ren {
        BrowserApp* app; BrowserTab* tab; GtkWidget* pop; bool done;
        static void commit(GtkEntry* e, Ren* r) {
            if (r->done) return;
            r->done = true;
            if (r->app->tab_alive(r->tab)) {
                const gchar* t = gtk_entry_get_text(e);
                r->tab->custom_title = t ? t : "";
                r->app->update_tab_label(r->tab);
            }
            gtk_popover_popdown(reinterpret_cast<GtkPopover*>(r->pop));
        }
    };
    auto* ren = new Ren{this, tab, pop, false};
    g_signal_connect_data(entry, "activate", reinterpret_cast<GCallback>(+[](GtkEntry* e, gpointer d) {
        Ren::commit(e, static_cast<Ren*>(d));
    }), ren, +[](gpointer d, void*) { delete static_cast<Ren*>(d); }, 0);
    g_signal_connect_data(entry, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget* w, GdkEvent* ev, gpointer d) -> gboolean {
        guint keyval = 0;
        gdk_event_get_keyval(ev, &keyval);
        if (keyval != GDK_KEY_Return && keyval != GDK_KEY_KP_Enter) return 0;
        Ren::commit(reinterpret_cast<GtkEntry*>(w), static_cast<Ren*>(d));
        return 1;  // handled: the entry does not also emit "activate"
    }), ren, nullptr, 0);
    gtk_widget_show_all(pop);
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(pop));
    gtk_widget_grab_focus(entry);
    gtk_editable_select_region(reinterpret_cast<GtkEditable*>(entry), 0, -1);
}

void BrowserApp::delete_site_data_for_tab(BrowserTab* tab, bool shared_too) {
    if (!tab_alive(tab)) return;
    const std::string host = PrivacyManager::extract_site_host(tab->uri);
    if (host.empty()) { show_status_toast("Open a website first: this tab has no site data."); return; }
    const std::string domain = site_modes::base_domain(host);
    privacy_.remove_saved_site(host);
    privacy_.remove_saved_domain(domain);
    WebKitWebsiteDataManager* mgr = tab->own_wdm ? tab->own_wdm : wdm_;
    if (!mgr) return;
    const bool both = shared_too && tab->own_wdm && wdm_;
    if (!tab->own_wdm || both) gtk_kept::forget_site(config_, privacy_.saved_dir(), domain);
    // report: the pass that tells the user and reloads the tab. There is one per call.
    struct Del { BrowserApp* app; BrowserTab* tab; WebKitWebsiteDataManager* mgr; std::string domain, host; bool report; };
    const auto types = static_cast<WebKitWebsiteDataTypes>(0x3FFF);  // every website data type
    const GAsyncReadyCallback remove_matches = +[](GObject*, GAsyncResult* res, gpointer d) {
        std::unique_ptr<Del> del(static_cast<Del*>(d));
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        GError* err = nullptr;
        GList* all = webkit_website_data_manager_fetch_finish(del->mgr, res, &err);
        if (err) { g_error_free(err); return; }
        GList* match = nullptr;
        for (GList* l = all; l; l = l->next) {
            auto* wd = static_cast<WebKitWebsiteData*>(l->data);
            const char* n = webkit_website_data_get_name(wd);
            const std::string name = n ? n : "";
            const bool hit = name == del->domain || name == del->host ||
                             (name.size() > del->domain.size() && name.compare(name.size() - del->domain.size() - 1, std::string::npos, "." + del->domain) == 0);
            if (hit) match = g_list_prepend(match, wd);
        }
        const auto types2 = static_cast<WebKitWebsiteDataTypes>(0x3FFF);
        if (match) webkit_website_data_manager_remove(del->mgr, types2, match, nullptr, nullptr, nullptr);
        if (del->report) {
            del->app->show_status_toast("Deleted cookies, storage and cache for " + del->domain + " and its subdomains.", 5000);
            if (del->app->tab_alive(del->tab) && del->tab->web_view) {
                del->app->go_step_view_ = del->tab->web_view;
                webkit_web_view_reload(del->tab->web_view);
            }
        }
        if (match) g_list_free(match);
        g_list_free_full(all, reinterpret_cast<void (*)(gpointer)>(webkit_website_data_unref));
    };
    // The tab's own store is asked first, while the tab is certainly there; the message then comes from the normal store.
    if (both) webkit_website_data_manager_fetch(mgr, types, nullptr, remove_matches, new Del{this, tab, mgr, domain, host, false});
    WebKitWebsiteDataManager* last = both ? wdm_ : mgr;
    webkit_website_data_manager_fetch(last, types, nullptr, remove_matches, new Del{this, tab, last, domain, host, true});
}

// [data] A49: "Forget this site" = history of the host and its subdomains, cookies and other site data (the existing
// delete_site_data_for_tab), the site's saved settings and its entries in "recently closed". Bookmarks stay. Asks first.
void BrowserApp::forget_site_for_tab(BrowserTab* tab) {
    if (!tab_alive(tab)) return;
    const std::string site = SitePrefs::host_of(tab->uri);  // lower-case, no "www."; "" for internal pages
    if (site.empty()) { show_status_toast("Open a website first: this tab has no site to forget."); return; }
    static bool asking = false;
    if (asking) return;
    asking = true;
    GtkWidget* dlg = gtk_dialog_new();
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg), "Forget this site");
    gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), reinterpret_cast<GtkWindow*>(window_));
    gtk_window_set_modal(reinterpret_cast<GtkWindow*>(dlg), 1);
    gtk_window_set_resizable(reinterpret_cast<GtkWindow*>(dlg), 0);
    GtkWidget* box = gtk_dialog_get_content_area(reinterpret_cast<GtkDialog*>(dlg));
    GtkWidget* lbl = gtk_label_new(("Forget " + site + "?\nIts history, cookies and stored data, its site settings and its recently closed tabs are deleted. Bookmarks stay.").c_str());
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(lbl), 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), lbl, 0, 0, 12);
    gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), "Cancel", 1);
    gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), "Forget this site", 2);
    gtk_dialog_set_default_response(reinterpret_cast<GtkDialog*>(dlg), 1);
    gtk_widget_show_all(box);
    const gint answer = gtk_dialog_run(reinterpret_cast<GtkDialog*>(dlg));
    gtk_widget_destroy(dlg);
    asking = false;
    if (answer != 2 || !tab_alive(tab)) return;
    const size_t history_removed = privacy_.remove_history_for_host(site);
    g_history_titles.keep_only(privacy_.history());  // [fix4] 3
    if (!g_site_prefs_path.empty()) g_site_prefs.refresh(g_site_prefs_path);  // also subdomains only another window stored
    for (const auto& h : ui_data::site_prefs_hosts_for(g_site_prefs, site)) g_site_prefs.clear(h);
    site_prefs_save();
    g_closed_tabs = ui_data::closed_tabs_without_host(g_closed_tabs, site);
    closed_tabs_save();
    for (const auto& t : tabs_) if (t->web_view && t->uri.rfind("perow://history", 0) == 0) load_uri_in_tab(t.get(), "perow://history/");
    show_status_toast("Forgot " + site + ": " + std::to_string(history_removed) + (history_removed == 1 ? " history entry" : " history entries") + " removed.", 5000);
    delete_site_data_for_tab(tab);  // cookies, storage and cache; reloads the tab when done
}

void BrowserApp::show_tab_menu(BrowserTab* tab, GdkEvent* event) {
    if (!tab_alive(tab)) return;
    GtkWidget* menu = gtk_menu_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(menu), "tab-menu");
    struct MAct { BrowserApp* app; BrowserTab* tab; std::function<void(BrowserApp*, BrowserTab*)> fn; };
    auto item = [&](GtkWidget* parent, const std::string& label, std::function<void(BrowserApp*, BrowserTab*)> fn) {
        GtkWidget* mi = gtk_menu_item_new_with_label(label.c_str());
        g_signal_connect_data(mi, "activate", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
            auto* a = static_cast<MAct*>(d);
            if (a->app->tab_alive(a->tab) && a->fn) a->fn(a->app, a->tab);
        }), new MAct{this, tab, std::move(fn)}, +[](gpointer d, void*) { delete static_cast<MAct*>(d); }, 0);
        gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(parent), mi);
    };
    auto sep = [&](GtkWidget* parent) { gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(parent), gtk_separator_menu_item_new()); };
    auto submenu = [&](const std::string& label) {
        GtkWidget* mi = gtk_menu_item_new_with_label(label.c_str());
        GtkWidget* sub = gtk_menu_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(sub), "tab-menu");
        gtk_menu_item_set_submenu(reinterpret_cast<GtkMenuItem*>(mi), sub);
        gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(menu), mi);
        return sub;
    };
    const std::string host = PrivacyManager::extract_site_host(tab->uri);
    const std::string domain = host.empty() ? "" : site_modes::base_domain(host);

    item(menu, tab->pinned ? "Unpin tab" : "Pin tab", [](BrowserApp* app, BrowserTab* t) { app->toggle_pin_tab(t); });
    item(menu, "Rename tab...", [](BrowserApp* app, BrowserTab* t) { app->rename_tab(t); });
    if (!tab->custom_title.empty())
        item(menu, "Use the page title again", [](BrowserApp* app, BrowserTab* t) { t->custom_title.clear(); app->update_tab_label(t); });
    sep(menu);
    item(menu, tab->tor_enabled ? "Tor for this tab: turn OFF" : "Tor for this tab: turn ON [TOR]",
         [](BrowserApp* app, BrowserTab* t) { app->select_tab(t); app->toggle_active_tab_tor(); });
    item(menu, tab->isolated ? "Isolation for this tab: turn OFF" : "Isolation for this tab: turn ON [ISO]",
         [](BrowserApp* app, BrowserTab* t) { app->select_tab(t); app->toggle_active_tab_isolation(); });
    if (!host.empty()) {
        sep(menu);
        item(menu, "Delete browsing data for " + domain, [](BrowserApp* app, BrowserTab* t) { app->delete_site_data_for_tab(t); });
        if (!tab->isolated && !tab->tor_enabled && !config_.tor_whole_browser && !SitePrefs::host_of(tab->uri).empty()) {
            const bool keep_on = gtk_kept::is_on(config_, privacy_, domain);
            item(menu, keep_on ? "Forget sign-in on " + domain + " when closing" : "Stay signed in on " + domain,
                 [domain, keep_on](BrowserApp* app, BrowserTab*) {
                     WebKitCookieManager* cm = app->wdm_ ? webkit_website_data_manager_get_cookie_manager(app->wdm_) : nullptr;
                     const std::string message = gtk_kept::set_site(app->config_, app->privacy_, cm, domain, !keep_on);
                     if (app->privacy_panel_ && gtk_widget_is_visible(app->privacy_panel_)) app->render_privacy_panel();
                     app->show_status_toast(message, 5000);
                 });
        }
        if (!tab->isolated && !tab->tor_enabled && !config_.tor_whole_browser && !SitePrefs::host_of(tab->uri).empty()) {
            // Per-site user agent: stored in Site settings and used for every visit to this site.
            GtkWidget* uam = submenu("User agent");
            const std::string site = SitePrefs::host_of(tab->uri);
            const std::string cur_ua = g_site_prefs.user_agent(site);
            for (const auto& up : ua_presets()) {
                const bool on = up.ua == cur_ua;
                item(uam, (on ? "\xE2\x97\x8F " : "\xE2\x97\x8B ") + up.label, [site, up](BrowserApp* app, BrowserTab* t) {
                    g_site_prefs.set_user_agent(site, up.ua);
                    site_prefs_save();
                    apply_site_view_settings(t->web_view, t->uri, false, false, app->build_user_agent(), app->config_.allow_popups);
                    app->show_status_toast("User agent for " + site + ": " + up.label, 4000);
                    if (t->web_view) { app->go_step_view_ = t->web_view; webkit_web_view_reload(t->web_view); }
                });
            }
        }
        GtkWidget* modes = submenu("Always open " + domain);
        const std::string cur = site_rules_.mode_for(host);
        for (const auto& [m, lbl] : {std::pair<std::string, std::string>{"iso", "Isolated [ISO]"}, {"tor", "Over Tor [TOR]"}, {"std", "Standard"}}) {
            item(modes, (cur == m ? "\xE2\x97\x8F " : "\xE2\x97\x8B ") + lbl, [domain, m](BrowserApp* app, BrowserTab* t) {
                app->site_rules_.set(domain, m);
                app->site_rules_.save(UserConfig::data_root_dir());
                app->show_status_toast(domain + ": " + site_modes::mode_label(m) + " from now on (typed links).", 5000);
                if (m != "std" && t == app->current_tab_) app->apply_site_mode_to_tab(t, m, t->uri);
            });
        }
        if (!cur.empty()) {
            sep(modes);
            item(modes, "Forget this site's mode", [domain](BrowserApp* app, BrowserTab*) {
                app->site_rules_.remove(domain);
                app->site_rules_.save(UserConfig::data_root_dir());
            });
        }
        // [data] A90: turn an enabled extension off (or on again) for this site and its subdomains. Web pages only.
        if (!tab->udp && ui_data::extension_site_menu_applies(tab->uri)) {
            std::vector<std::pair<std::string, std::string>> enabled_exts;  // id, name
            for (const auto& e : extensions_.all()) if (e.enabled) enabled_exts.emplace_back(e.id, e.name);
            if (!enabled_exts.empty()) {
                GtkWidget* xm = submenu("Extensions on this site");
                for (const auto& [ext_id, ext_name] : enabled_exts) {
                    item(xm, ui_data::extension_site_label(ext_name, extensions_.is_extension_allowed(ext_id, tab->uri)),
                         [ext_id = ext_id](BrowserApp* app, BrowserTab* t) {
                        const bool run_here = app->extensions_.is_extension_allowed(ext_id, t->uri);
                        if (!app->extensions_.set_extension_excluded(ext_id, t->uri, run_here)) {
                            app->show_status_toast("The extension setting could not be saved.", 4000);
                            return;
                        }
                        app->rebuild_user_scripts();
                        if (const HoreyeusExtension* up = app->extensions_.find(ext_id)) app->apply_extension_live_to_all_tabs(*up);
                        app->show_status_toast(run_here ? "Extension turned off on this site." : "Extension turned on for this site.", 4000);
                        if (t->web_view) { app->go_step_view_ = t->web_view; webkit_web_view_reload(t->web_view); }  // an applied script is gone only after a reload
                    });
                }
            }
        }
    }
    sep(menu);
    item(menu, "Reload tab", [](BrowserApp* app, BrowserTab* t) {
        if (t->web_view && tab_extra(t->web_view).sleeping) { app->select_tab(t); return; }  // [life] an unloaded tab loads its page when shown
        if (t->web_view) { app->go_step_view_ = t->web_view; webkit_web_view_reload(t->web_view); }
    });
    item(menu, "Unload tab", [](BrowserApp* app, BrowserTab* t) { app->unload_tab(t); });  // [life] A77
    item(menu, "Duplicate tab", [](BrowserApp* app, BrowserTab* t) { app->select_tab(t); app->duplicate_current_tab(); });
    item(menu, "Copy link", [](BrowserApp* app, BrowserTab* t) {
        if (t->uri.empty()) return;
        app->copy_text_to_clipboard(t->uri);
        app->show_status_toast("Link copied.", 2000);
    });
    // [tabs] A55: tab groups (a pinned tab is never grouped)
    if (!tab->pinned) {
        sep(menu);
        item(menu, "Add to new group...", [](BrowserApp* app, BrowserTab* t) { app->tab_group_new(t); });
        const std::vector<int> group_ids = tab_groups_.groups();
        if (!group_ids.empty()) {
            GtkWidget* sub = submenu("Add to group");
            size_t shown = 0;
            for (int g : group_ids) {
                if (++shown > 20) break;
                item(sub, uitabs::group_chip_label(tab_groups_.name(g)), [g](BrowserApp* app, BrowserTab* t) { app->tab_group_assign(t, g); });
            }
        }
        if (tab_groups_.group_of(tab->tab_id))
            item(menu, "Remove from group", [](BrowserApp* app, BrowserTab* t) { app->tab_groups_.unassign(t->tab_id); app->tab_groups_refresh(); });
    }
    sep(menu);
    item(menu, "Close tab", [](BrowserApp* app, BrowserTab* t) { app->close_tab(t); });
    item(menu, "Close other tabs", [](BrowserApp* app, BrowserTab* t) { app->close_other_tabs(t); });
    item(menu, "Close tabs to the right", [](BrowserApp* app, BrowserTab* t) { app->close_tabs_to_the_right(t); });
    gtk_widget_show_all(menu);
    gtk_menu_attach_to_widget(reinterpret_cast<GtkMenu*>(menu), tab->tab_btn, nullptr);
    gtk_menu_popup_at_pointer(reinterpret_cast<GtkMenu*>(menu), event);
}

void BrowserApp::prompt_install_extension(const HoreyeusExtension& incoming) {
    GtkWidget* dlg = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(dlg, "ext-dialog");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg), "INSTALL PEROW EXTENSION");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(dlg), 520, 260);
    gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), reinterpret_cast<GtkWindow*>(window_));
    gtk_window_set_modal(reinterpret_cast<GtkWindow*>(dlg), 1);
    gtk_window_set_position(reinterpret_cast<GtkWindow*>(dlg), 4);

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_add(reinterpret_cast<GtkContainer*>(dlg), box);

    std::string hdr = "INSTALL EXTENSION: " + (incoming.name.empty() ? incoming.id : incoming.name) +
                      " (v" + (incoming.version.empty() ? "1.0.0" : incoming.version) + ")";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), make_wrapped_lbl(hdr, "panel-title", 58), 0, 1, 0);

    std::string desc = incoming.description.empty()
        ? "Use this extension GLOBALLY across all websites, or only on specific website(s)?\n(Auto-imported into PEROW next session.)"
        : incoming.description + "\n\nUse GLOBALLY across all websites, or only on specific website(s)? (Auto-imported next session.)";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), make_wrapped_lbl(desc, "panel-summary", 60), 0, 1, 0);

    GtkWidget* site_entry = gtk_entry_new();
    gtk_widget_set_name(site_entry, "url-entry");
    std::string default_site = incoming.site_pattern;
    if (default_site.empty() || default_site == "*") {
        default_site = (current_tab_ && current_tab_->uri.rfind("http", 0) == 0)
            ? ExtensionsManager::extract_host(current_tab_->uri) : "example.com";
    }
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(site_entry), default_site.c_str());
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), site_entry, 0, 1, 0);

    GtkWidget* btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* global_btn = gtk_button_new_with_label("YES — USE GLOBALLY (ALL SITES)");
    gtk_style_context_add_class(gtk_widget_get_style_context(global_btn), "plain-btn");
    gtk_style_context_add_class(gtk_widget_get_style_context(global_btn), "bm-active");
    GtkWidget* site_btn = gtk_button_new_with_label("NO — SPECIFIC SITE ONLY");
    gtk_style_context_add_class(gtk_widget_get_style_context(site_btn), "plain-btn");
    GtkWidget* cancel_btn = gtk_button_new_with_label("CANCEL");
    gtk_style_context_add_class(gtk_widget_get_style_context(cancel_btn), "plain-btn");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), global_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), site_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(btn_row), cancel_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(box), btn_row, 0, 1, 4);

    struct PromptState { BrowserApp* app; HoreyeusExtension ext; GtkWidget* dlg; GtkWidget* site_entry; };
    auto* st = new PromptState{this, incoming, dlg, site_entry};

    horeyeus_signal_connect(global_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* ps = static_cast<PromptState*>(d);
        HoreyeusExtension e = ps->ext;
        e.global = true; e.enabled = true; e.site_pattern = "*";
        HoreyeusExtension saved = ps->app->extensions_.install_or_update(e);
        if(saved.id.empty()){ps->app->show_status_toast("Extension save failed");return;}
        ps->app->rebuild_user_scripts();
        ps->app->apply_extension_live_to_all_tabs(saved);
        for (const auto& t : ps->app->tabs_) {
            if (t->uri.rfind("perow://settings", 0) == 0 || t->uri.rfind("perow://extensions", 0) == 0)
                ps->app->load_uri_in_tab(t.get(), "perow://extensions/");
        }
        ps->app->show_status_toast("Installed " + saved.name + " for all websites.", 8000);
        gtk_widget_destroy(ps->dlg);
    }), st);

    horeyeus_signal_connect(site_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* ps = static_cast<PromptState*>(d);
        HoreyeusExtension e = ps->ext;
        e.global = false; e.enabled = true;
        const gchar* txt = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(ps->site_entry));
        e.site_pattern = (txt && *txt) ? trim_ws(txt) : "example.com";
        HoreyeusExtension saved = ps->app->extensions_.install_or_update(e);
        if(saved.id.empty()){ps->app->show_status_toast("Extension save failed");return;}
        ps->app->rebuild_user_scripts();
        ps->app->apply_extension_live_to_all_tabs(saved);
        for (const auto& t : ps->app->tabs_) {
            if (t->uri.rfind("perow://settings", 0) == 0 || t->uri.rfind("perow://extensions", 0) == 0)
                ps->app->load_uri_in_tab(t.get(), "perow://extensions/");
        }
        ps->app->show_status_toast("Installed " + saved.name + " for " + saved.site_pattern + ".", 8000);
        gtk_widget_destroy(ps->dlg);
    }), st);

    horeyeus_signal_connect(cancel_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        gtk_widget_destroy(static_cast<PromptState*>(d)->dlg);
    }), st);

    g_signal_connect_data(dlg, "destroy", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer) {}),
                          st, +[](gpointer d, void*) { delete static_cast<PromptState*>(d); }, 0);
    gtk_widget_show_all(dlg);
}

// ==================== SPLIT SCREEN ====================
void BrowserApp::toggle_split_screen(const std::string& second_url) {
    if (split_tab_) { close_split_screen(); return; }
    BrowserTab* candidate = nullptr;
    if (!second_url.empty()) candidate = open_tab(second_url, false);
    else {
        for (const auto& t : tabs_) if (t.get() != current_tab_) { candidate = t.get(); break; }
        if (!candidate) candidate = open_tab("perow://home/", false);
    }
    split_with_tab(candidate);
}

void BrowserApp::split_with_tab(BrowserTab* tab) {
    if (!tab || !tab->web_view || tab == current_tab_) return;
    if (split_tab_ == tab) return;
    if (split_tab_) close_split_screen();
    {   // [life] A76/A77: a tab shown in the split pane must have its page: an unloaded or never loaded tab loads now
        TabExtra& lx = tab_extra(tab->web_view);
        if (lx.lazy) { lx.lazy = false; lx.sleeping = false; load_uri_in_tab(tab, tab->uri); }
        else memory_saver_wake(tab);
    }
    GtkWidget* wv = reinterpret_cast<GtkWidget*>(tab->web_view);
    g_object_ref(wv);
    gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_), wv);
    if (page >= 0) gtk_notebook_remove_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_web_holder_), wv, 1, 1, 0);
    g_object_unref(wv);
    gtk_widget_show(wv);

    split_tab_ = tab;
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(split_title_lbl_),
                       ("SPLIT: " + (tab->title.empty() ? tab->uri : tab->title)).c_str());
    gtk_widget_show_all(split_container_);
    gint w = gtk_widget_get_allocated_width(workspace_paned_);
    if (w > 400) gtk_paned_set_position(reinterpret_cast<GtkPaned*>(workspace_paned_), w / 2);
    if (split_btn_) gtk_style_context_add_class(gtk_widget_get_style_context(split_btn_), "bm-active");
    update_tab_styles();
    show_status_toast("SPLIT-SCREEN ON (click SPLIT or [UNSPLIT] to restore single pane)");
}

void BrowserApp::swap_split_tabs() {
    if (!split_tab_ || !current_tab_ || split_tab_ == current_tab_) return;
    BrowserTab* old_left = current_tab_;
    BrowserTab* old_right = split_tab_;
    close_split_screen();
    select_tab(old_right);
    split_with_tab(old_left);
}

void BrowserApp::close_split_screen() {
    if (!split_tab_) return;
    BrowserTab* tab = split_tab_;
    split_tab_ = nullptr;
    if (tab->web_view) {
        GtkWidget* wv = reinterpret_cast<GtkWidget*>(tab->web_view);
        if (gtk_widget_get_parent(wv) == split_web_holder_) {
            g_object_ref(wv);
            gtk_container_remove(reinterpret_cast<GtkContainer*>(split_web_holder_), wv);
            gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(notebook_), wv, nullptr);
            g_object_unref(wv);
            gtk_widget_show(wv);
        }
    }
    gtk_widget_hide(split_container_);
    if (split_btn_) gtk_style_context_remove_class(gtk_widget_get_style_context(split_btn_), "bm-active");
    update_tab_styles();
}

// ==================== THEME, SCALE AND PRIVACY TOGGLES ====================
void BrowserApp::set_theme(const std::string& name) {
    config_.set_theme_by_name(name);
    config_.save();
    apply_theme_css();
    rebuild_user_scripts();
    sync_theme_to_webviews();
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://home", 0) == 0 ||
            t->uri.rfind("perow://bookmarks", 0) == 0 ||
            t->uri.rfind("perow://reading", 0) == 0 ||
            t->uri.rfind("perow://downloads", 0) == 0 ||
            t->uri.rfind("perow://history", 0) == 0 ||
            t->uri.rfind("perow://account", 0) == 0 ||
            t->uri.rfind("perow://settings", 0) == 0 ||
            t->uri.rfind("perow://extensions", 0) == 0) {
            load_uri_in_tab(t.get(), t->uri);
        }
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast("THEME SWITCHED -> " + config_.theme_name());
}

void BrowserApp::cycle_theme() {
    config_.cycle_theme();
    set_theme(config_.theme_name());
}

void BrowserApp::set_window_scale(double scale, bool persist) {
    if(!std::isfinite(scale))return;
    config_.set_ui_scale(scale);
    if (persist) config_.save();
    apply_theme_css();
    apply_beta_layout();  // sidebar / inline-tab widths follow the UI scale (no-op without HOREYEUS_DEV=1)
    for (auto& t : tabs_) {
        if (t->web_view) {
            webkit_web_view_set_zoom_level(t->web_view, std::clamp(t->zoom_level * config_.ui_scale, 0.5, 3.0));
        }
    }
    if (ai_panel_tab_ && ai_panel_tab_->web_view) {  // the popover is sized again each time it opens
        webkit_web_view_set_zoom_level(ai_panel_tab_->web_view, std::clamp(config_.ui_scale, 0.5, 3.0));
        refresh_ai_panel_if_stale();
    }
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("perow://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "perow://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    int pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
    show_status_toast("WINDOW SCALE -> " + std::to_string(pct) + "%", 3500);
}

void BrowserApp::adjust_window_scale(double delta, bool reset) {
    set_window_scale(reset ? 1.0 : (config_.ui_scale + delta), true);
}

void BrowserApp::toggle_tab_isolation_mode() {
    config_.isolate_tabs = !config_.isolate_tabs;
    config_.save();  // the switch is kept for the next start
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("perow://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "perow://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(config_.isolate_tabs
        ? "TAB ISOLATION ON: every new tab uses its own ephemeral isolated container (cookies/storage never shared). Click ISO again to turn OFF."
        : "TAB ISOLATION OFF: new tabs use the standard shared session (existing [ISO] tabs stay isolated until toggled/closed).");
}

void BrowserApp::toggle_active_tab_isolation() {
    if (!current_tab_) return;
    bool next_iso = !current_tab_->isolated;
    rebuild_tab_webview(current_tab_, next_iso, current_tab_->tor_enabled);
    update_tab_styles();
    update_tab_label(current_tab_);
    update_privacy_control_buttons();
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(next_iso
        ? "ACTIVE TAB ISOLATED [ISO]: dedicated ephemeral container created (zero cookie/storage sharing)."
        : "ACTIVE TAB UN-ISOLATED: returned to standard browser session.");
}

void BrowserApp::toggle_tor_whole_browser() {
    config_.tor_whole_browser = !config_.tor_whole_browser;
    config_.save();  // the switch is kept for the next start
    if (config_.tor_whole_browser) {
        for (auto& t : tabs_) go_udp_stop(t->udp, true);
        active_tor_proxy_uri_="socks5://127.0.0.1:"+std::to_string(config_.tor_socks_port);
        apply_tor_proxy_to_wdm(wdm_,true,active_tor_proxy_uri_);
        for(auto& t:tabs_) {
            webkit_web_view_stop_loading(t->web_view);
            if(t->own_wdm)apply_tor_proxy_to_wdm(t->own_wdm,true,active_tor_proxy_uri_);
        }
        TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (!st.running) {
            active_tor_proxy_uri_ = "socks5://127.0.0.1:" + std::to_string(config_.tor_socks_port);
            apply_tor_proxy_to_wdm(wdm_, true, active_tor_proxy_uri_);
            for(auto& t:tabs_) {
                if(t->own_wdm) apply_tor_proxy_to_wdm(t->own_wdm,true,active_tor_proxy_uri_);
                webkit_web_view_stop_loading(t->web_view);
                t->pending_tor_url=t->uri;
                load_uri_in_tab(t.get(),"perow://tor-blocked/");
            }
            update_tab_styles();
            update_privacy_control_buttons();
            show_status_toast(st.message, 9000);
            return;
        }
        active_tor_proxy_uri_ = st.proxy_uri;
        apply_tor_proxy_to_wdm(wdm_, true, active_tor_proxy_uri_);
        for (auto& t : tabs_) {
            rebuild_tab_webview(t.get(),true,t->tor_enabled);
            update_tab_label(t.get());
        }
        show_status_toast("WHOLE-BROWSER TOR MODE ON — " + st.message + " (click TOR again to turn OFF)", 9000);
    } else {
        apply_tor_proxy_to_wdm(wdm_, false, active_tor_proxy_uri_);
        for (auto& t : tabs_) {
            if(!t->pending_tor_url.empty()){t->uri=t->pending_tor_url;t->pending_tor_url.clear();}
            rebuild_tab_webview(t.get(),t->isolated,t->tor_enabled);
            update_tab_label(t.get());
        }
        show_status_toast("WHOLE-BROWSER TOR MODE OFF — direct connections restored.");
    }
    update_tab_styles();
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("perow://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "perow://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
}

void BrowserApp::toggle_active_tab_tor() {
    if (!current_tab_) return;
    bool next_tor = !current_tab_->tor_enabled;
    std::string note;
    if (next_tor) {
        go_udp_stop(current_tab_->udp, true);
        TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (!st.running) {
            current_tab_->pending_tor_url=current_tab_->uri;
            current_tab_->uri="perow://tor-blocked/";
            rebuild_tab_webview(current_tab_,true,true);
            show_status_toast(st.message, 9000); return;
        }
        active_tor_proxy_uri_ = st.proxy_uri;
        note = st.message;
    }
    // A Tor tab always uses its own isolated ephemeral container so Tor cookies never mix with clearnet!
    rebuild_tab_webview(current_tab_, next_tor ? true : current_tab_->isolated, next_tor);
    update_tab_styles();
    update_tab_label(current_tab_);
    update_privacy_control_buttons();
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(next_tor
        ? ("ACTIVE TAB IN TOR MODE [TOR]: " + note)
        : "ACTIVE TAB TOR OFF: tab returned to direct connection.");
}

void BrowserApp::toggle_js_blocker() {
    config_.js_blocker_enabled = !config_.js_blocker_enabled;
    config_.save();  // the switch is kept for the next start
    for (auto& t : tabs_) {
        apply_js_policy_for_tab(t.get());
        if (t.get() == current_tab_ && t->web_view && t->uri.rfind("perow://", 0) != 0) {
            go_step_view_ = t->web_view;
            webkit_web_view_reload(t->web_view);
        }
    }
    update_privacy_control_buttons();
    if (current_tab_ && current_tab_->uri.rfind("perow://home", 0) == 0) {
        load_uri_in_tab(current_tab_, "perow://home/");
    }
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    show_status_toast(config_.js_blocker_enabled
        ? "JS BLOCKER ON: external site JavaScript disabled (click JS:BLK again to turn OFF)."
        : "JS BLOCKER OFF: JavaScript enabled normally.");
}

void BrowserApp::update_privacy_control_buttons() {
    if (iso_btn_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(iso_btn_);
        bool on = config_.isolate_tabs || (current_tab_ && current_tab_->isolated);
        gtk_button_set_label(reinterpret_cast<GtkButton*>(iso_btn_),
                             config_.isolate_tabs ? "ISO:ON" : (on ? "ISO:TAB" : "ISO:OFF"));
        if (on) gtk_style_context_add_class(sc, "toggle-on");
        else gtk_style_context_remove_class(sc, "toggle-on");
    }
    if (tor_btn_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(tor_btn_);
        bool tab_tor = (current_tab_ && current_tab_->tor_enabled);
        gtk_button_set_label(reinterpret_cast<GtkButton*>(tor_btn_),
                             config_.tor_whole_browser ? "TOR:ALL" : (tab_tor ? "TOR:TAB" : "TOR:OFF"));
        if (config_.tor_whole_browser || tab_tor) gtk_style_context_add_class(sc, "toggle-tor");
        else gtk_style_context_remove_class(sc, "toggle-tor");
    }
    if (js_btn_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(js_btn_);
        gtk_button_set_label(reinterpret_cast<GtkButton*>(js_btn_),
                             config_.js_blocker_enabled ? "JS:BLK" : "JS:ON");
        if (config_.js_blocker_enabled) gtk_style_context_add_class(sc, "toggle-warn");
        else gtk_style_context_remove_class(sc, "toggle-warn");
    }
    if (scale_btn_) {
        int pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
        gtk_button_set_label(reinterpret_cast<GtkButton*>(scale_btn_), (std::to_string(pct) + "%").c_str());
    }
}

// ==================== UI STARTUP ====================
void BrowserApp::init_ui(const std::string& initial_url) {
    // Installer hand-off (reskins picked in the installer): consumed once, then deleted.
    if (reskin::consume_seed_file(config_, UserConfig::data_root_dir())) config_.save();
    if (ui_i18n::consume_language_seed(config_, UserConfig::data_root_dir())) config_.save();
    site_rules_.load(UserConfig::data_root_dir());
    keymap_.load(UserConfig::data_root_dir());
    closed_tabs_load(UserConfig::data_root_dir(), config_);
    site_prefs_load(UserConfig::data_root_dir());

    // Remembered downloads (Settings -> General): the saved list comes back, and every change of state saves it.
    const auto dl_log = std::make_shared<download_log::Window>();
    download_log::open(*dl_log, config_, UserConfig::data_root_dir(), downloads_, next_download_id_);
    download_log::on_switched() = [dl_log](bool on) {
        download_log::switched(*dl_log, on, UserConfig::data_root_dir());
        if (on && g_downloads_push) g_downloads_push(true);
    };
    g_downloads_push = [this, dl_log](bool force) {
        if (force) download_log::changed(*dl_log, config_, UserConfig::data_root_dir(), downloads_, g_download_private);
        static gint64 last_push = 0;
        const gint64 now = g_get_monotonic_time();
        if (!force && now - last_push < 250000) return;
        last_push = now;
        const std::string js = build_downloads_update_js(downloads_, &g_download_live);
        for (const auto& t : tabs_)
            if (t->web_view && t->uri.rfind("perow://downloads", 0) == 0)
                webkit_web_view_evaluate_javascript(t->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
    };
    wdm_ = webkit_website_data_manager_new(
        "base-data-directory", privacy_.data_dir().c_str(),
        "base-cache-directory", privacy_.cache_dir().c_str(),
        nullptr);
    // Tor for the whole browser was left on: the proxy is set before any tab exists, so nothing can load directly.
    // If Tor is not reachable the proxy stays and pages fail into the tor-blocked page (never a direct connection).
    if (config_.tor_whole_browser)
        active_tor_proxy_uri_ = "socks5://127.0.0.1:" + std::to_string(config_.tor_socks_port);
    apply_tor_proxy_to_wdm(wdm_, config_.tor_whole_browser, active_tor_proxy_uri_);
    web_ctx_ = webkit_web_context_new_with_website_data_manager(wdm_);
    webkit_web_context_set_favicon_database_directory(web_ctx_, privacy_.favicon_dir().c_str());
    apply_spell_to_context(web_ctx_, config_);
    webkit_web_context_set_cache_model(web_ctx_, WEBKIT_CACHE_MODEL_WEB_BROWSER);
    webkit_web_context_register_uri_scheme(web_ctx_, "perow", on_horeyeus_scheme, this, nullptr);
    webkit_security_manager_register_uri_scheme_as_secure(webkit_web_context_get_security_manager(web_ctx_), "goudp");
    register_go_runtime_scheme(web_ctx_);
    horeyeus_signal_connect(web_ctx_, "download-started", reinterpret_cast<GCallback>(on_download_started), this);
    privacy_.attach_webkit(web_ctx_, wdm_);
    // "Stay signed in": the kept cookies are in the shared store before the first page loads.
    gtk_kept::load(wdm_ ? webkit_website_data_manager_get_cookie_manager(wdm_) : nullptr, config_, privacy_.saved_dir());

    extensions_.init(config_.extensions_dir());

    vault_crypto_ = std::make_unique<passkeys::OpenSslCryptoBackend>();
    vault_ = std::make_unique<Vault>(*vault_crypto_);
    vault_->set_enabled(config_.password_manager_enabled);

    // AI companion: secrets live in the system keyring when there is one, else in an encrypted file.
    ai_os_secret_ = std::make_unique<passkeys::LibsecretOsSecretStore>();
    ai_secrets_ = std::make_unique<ai::SecretStore>(*vault_crypto_, ai_os_secret_.get(), config_.data_root_dir());
    ai_ = std::make_unique<ai::AiService>(*ai_secrets_, config_.data_root_dir());
    {
        ai::BridgeHost h;
        h.toast = [this](const std::string& t) { show_status_toast(t, 5000); };
        h.open_tab = [this](const std::string& u) { open_tab(u, true); };
        h.open_folder = [](const std::string& path) {
            const pid_t child = ::fork();
            if (child == 0) {
                ::setsid();
                if (::fork() != 0) ::_exit(0);
                char* argv[] = {const_cast<char*>("xdg-open"), const_cast<char*>(path.c_str()), nullptr};
                ::execvp("xdg-open", argv);
                ::_exit(127);
            } else if (child > 0) {
                int st = 0;
                ::waitpid(child, &st, 0);
            }
        };
        h.run_on_ui = [](std::function<void()> fn) {
            // Called from worker threads; the work runs on the GTK main loop. The bridge checks its own alive flag.
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<std::function<void()>> f(static_cast<std::function<void()>*>(d));
                (*f)();
                return 0;
            }, new std::function<void()>(std::move(fn)));
        };
        h.save_config = [this]() { config_.save(); };
        h.last_page = [this]() { return ai_last_page_; };
        ai_bridge_ = std::make_unique<ai::AiBridge>(config_, account_, *ai_, *ai_secrets_, std::move(h));
    }
    ai_->set_renderer([this](const std::string& url, const std::string& shot, std::string& text, std::string& err) -> bool {
        static std::atomic<uintptr_t> next_id{1};
        auto job = std::make_shared<HiddenJob>();
        job->url = url;
        job->shot = shot;
        job->alive = app_alive_flag();
        const uintptr_t id = next_id++;
        struct Start { BrowserApp* app; std::shared_ptr<HiddenJob> job; uintptr_t id; };
        { std::lock_guard<std::mutex> lk(g_hidden_mu); g_hidden_jobs[id] = job; }
        g_idle_add(+[](gpointer d) -> gboolean {
            std::unique_ptr<Start> st(static_cast<Start*>(d));
            if (!st->job->alive->load()) { hidden_finish(st->job, st->id, false, "", "the browser is closing"); return 0; }
            st->job->ua = st->app->build_user_agent();
            hidden_start(st->job, st->id);
            return 0;
        }, new Start{this, job, id});
        std::unique_lock<std::mutex> lk(job->m);
        if (!job->cv.wait_for(lk, std::chrono::seconds(35), [&] { return job->done; })) {
            err = "the page took too long";
            return false;
        }
        text = job->text; err = job->err;
        return job->ok;
    });

    passkeys_ = std::make_unique<passkeys::GtkPasskeyBridge>(
        [this](WebKitUserContentManager* manager) {
            passkeys::GtkPasskeyBridge::Sender s;
            for (const auto& t : tabs_) {
                if (t->content_manager != manager) continue;
                s.view = t->web_view;
                s.private_mode = t->isolated || t->tor_enabled || config_.tor_whole_browser;
                // Only the visible tab of the focused browser window may open a passkey prompt.
                s.foreground = (t.get() == current_tab_) && window_ &&
                               gtk_window_is_active(reinterpret_cast<GtkWindow*>(window_));
                break;
            }
            return s;
        },
        [this]() { return reinterpret_cast<GtkWindow*>(window_); },
        app_alive_flag());

    ucm_ = webkit_user_content_manager_new();
    rebuild_user_scripts();
    webkit_user_content_manager_register_script_message_handler(ucm_, "horeyeus");
    horeyeus_signal_connect(ucm_, "script-message-received::horeyeus",
                            reinterpret_cast<GCallback>(on_script_message), this);

    apply_theme_css();
    build_window();

    if (config_.tor_whole_browser) {
        const TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (st.running) {
            active_tor_proxy_uri_ = st.proxy_uri;
            apply_tor_proxy_to_wdm(wdm_, true, active_tor_proxy_uri_);
        } else {
            show_status_toast("Tor is on but not reachable: pages stay blocked until it runs. " + st.message, 9000);
        }
    }

    const bool first_run = !config_.beta.prompted;
    if (!config_.restore_tabs) {  // [fix] item 9: with "reopen my tabs" off, no saved tab groups are left behind
        std::error_code gec;
        fs::remove(fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", gec);
    }
    const std::vector<port::SavedTab> session = port::load_open_session(config_, UserConfig::data_root_dir());
    std::vector<std::string> reopen;
    for (const auto& st : session) reopen.push_back(st.url);
    if (!initial_url.empty()) {
        open_tab(initial_url, true);
    } else if (!reopen.empty()) {  // Settings -> Reopen last tabs
        life_lazy_open_ = true;  // [life] A76: the first tab loads, the others start unloaded and load when first selected
        std::vector<uint64_t> restored_ids;  // [tabs] A55: tab groups come back by position
        // [fix3] 4: the tab that was selected at exit comes back selected (default: the first). Only that tab loads; while the
        // others are opened, none of them counts as "the shown one" (g_restore_defer_shown), so the first does not load either.
        const size_t want_sel = fix3::read_selected(port::open_tabs_path(UserConfig::data_root_dir()), reopen.size()).value_or(0);
        g_restore_defer_shown = want_sel != 0;
        BrowserTab* sel_tab = nullptr;
        for (size_t i = 0; i < reopen.size(); ++i) {
            BrowserTab* t = open_tab(reopen[i], i == want_sel);
            if (i == want_sel) sel_tab = t;
            if (t && session[i].pinned) set_tab_pinned(t, true, false);
            restored_ids.push_back(t ? t->tab_id : 0);
        }
        g_restore_defer_shown = false;
        if (sel_tab && sel_tab != current_tab_ && tab_alive(sel_tab)) select_tab(sel_tab);
        life_lazy_open_ = false;
        tab_groups_load(restored_ids);
    } else if (!privacy_.restored_tabs().empty()) {
        bool first = true;
        life_lazy_open_ = true;  // [life] A76
        for (const auto& u : privacy_.restored_tabs()) {
            open_tab(u, first);
            first = false;
        }
        life_lazy_open_ = false;
        show_status_toast("RESTORED SESSION (" + std::to_string(privacy_.restored_tabs().size()) +
                          " tabs) — " + std::to_string(extensions_.all().size()) + " extension(s) auto-imported.");
    } else if (!first_run) {
        // Settings -> General "Open these pages" replaces the home page (reopened tabs still win above).
        const std::vector<std::string> pages = startup_pages::effective(config_.startup_pages, config_.startup_url);
        if (pages.empty()) open_tab(config_.homepage.empty() ? "perow://home/" : config_.homepage, true);
        for (size_t i = 0; i < pages.size(); ++i) open_tab(pages[i], i == 0);
    }
    // At most ONE tab opens by itself next to the tabs the user asked for. First run (fresh install, or first
    // launch after updating from a build without reskins): only the onboarding page, so a fresh start is not busy
    // (the AI choice stays reachable from the menu and Settings). Later runs: the AI choice, once per options
    // revision, never blocks the first tab, and not when one of the opened tabs is already the AI page.
    if (first_run) {
        open_tab("perow://reskins/", initial_url.empty());
    } else if (fix3::ai_autoopen_due(ai::needs_onboarding(config_.ai_onboarded_version), config_.ai_autoopen_shown, ai::kOnboardingRevision) &&
               !port::opens_page(reopen, "perow://ai") &&
               !port::opens_page(privacy_.restored_tabs(), "perow://ai")) {
        open_tab("perow://ai/", false);
        // [fix3] 8: it opens by itself once per options revision (the page still shows its choices whenever it is opened, because
        // it reads ai_onboarded_version, which stays as it is until the user answers).
        config_.ai_autoopen_shown = ai::onboarding_done_value();
        config_.save();
    }
    g_filter_loaded = [this](bool changed, const std::string& message) {
        if (changed) rebuild_user_scripts();
        if (!message.empty()) show_status_toast(message, 6000);
    };
    filter_list_reload(config_);
    update_privacy_badge();
    update_privacy_control_buttons();
    ui_ready_ = true;
}

// ==================== WINDOW CONSTRUCTION ====================
namespace {

// Window geometry that survives a restart (window_state.hpp holds the logic; this is the GTK glue). One window per
// process, so the state lives in a file-local struct. Positions are only restored on X11: Wayland clients cannot place
// their own window, so there only the size and the maximized state come back.
struct WinGeom {
    window_state::WindowState normal{0, 0, 1360, 860, false};  // last size and place while neither maximized nor fullscreen
    bool fullscreen = false;
    guint timer = 0;
    GtkWidget* window = nullptr;
};
WinGeom& win_geom() {
    static WinGeom g;
    return g;
}
// The display type the toolkit uses. The class says it for sure; the display's name is only the socket name, which can be anything.
std::string gdk_display_type() {
    GdkDisplay* d = gdk_display_get_default();
    const char* n = d ? g_type_name_from_instance(d) : nullptr;
    const std::string type = n ? n : "";
    return type == "GdkWaylandDisplay" ? "Wayland" : type == "GdkX11Display" ? "X11" : "";
}
bool win_is_wayland() { return gdk_display_type() == "Wayland"; }
window_state::Rect win_monitor_area(int px, int py) {
    window_state::Rect r;
    GdkScreen* sc = gdk_screen_get_default();
    if (!sc) return r;
    GtkAllocation a{0, 0, 0, 0};
    gdk_screen_get_monitor_workarea(sc, gdk_screen_get_monitor_at_point(sc, px, py), &a);
    r.x = a.x; r.y = a.y; r.w = a.width; r.h = a.height;
    return r;
}
// Reads the saved state, fits it to the monitor and applies it to the not yet shown window.
void win_restore(GtkWidget* window) {
    WinGeom& g = win_geom();
    g.window = window;
    const auto saved = window_state::load(UserConfig::data_root_dir());
    if (!saved) return;
    const bool wayland = win_is_wayland();
    const window_state::Rect mon = win_monitor_area(wayland ? 0 : saved->x + saved->w / 2, wayland ? 0 : saved->y + saved->h / 2);
    window_state::WindowState st = window_state::clamp_to_monitor(*saved, mon);
    g.normal = st;
    g.normal.maximized = false;
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(window), st.w, st.h);
    if (!wayland) gtk_window_move(reinterpret_cast<GtkWindow*>(window), st.x, st.y);
    if (saved->maximized) gtk_window_maximize(reinterpret_cast<GtkWindow*>(window));
}
// Writes the current geometry (the last normal size while maximized, so un-maximizing gives a sensible window).
void win_save_now() {
    WinGeom& g = win_geom();
    if (!g.window) return;
    GtkWindow* w = reinterpret_cast<GtkWindow*>(g.window);
    const bool maximized = gtk_window_is_maximized(w) != 0;
    if (!maximized && !g.fullscreen) {
        int width = 0, height = 0, x = g.normal.x, y = g.normal.y;
        gtk_window_get_size(w, &width, &height);
        if (!win_is_wayland()) gtk_window_get_position(w, &x, &y);
        if (window_state::valid_size(width, height)) g.normal = {x, y, width, height, false};
    }
    window_state::WindowState out = g.normal;
    out.maximized = maximized;
    window_state::save(UserConfig::data_root_dir(), out);
}
// Debounce: every size/place/state change restarts a short timer, the file is written once things settle.
void win_schedule_save() {
    WinGeom& g = win_geom();
    if (g.timer) g_source_remove(g.timer);
    g.timer = g_timeout_add(800, +[](gpointer) -> gboolean {
        win_geom().timer = 0;
        if (app_alive_flag() && app_alive_flag()->load()) win_save_now();
        return 0;
    }, nullptr);
}

// Fits the bookmarks bar from an idle: size-allocate must not change visibility itself.
void bm_schedule_fit(BrowserApp* app) {
    if (app->bm_fit_pending_) return;
    app->bm_fit_pending_ = true;
    struct Fit { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; };
    g_idle_add(+[](gpointer p) -> gboolean {
        std::unique_ptr<Fit> f(static_cast<Fit*>(p));
        if (!f->alive || !f->alive->load()) return 0;
        f->app->bm_fit_pending_ = false;
        f->app->fit_bookmarks_bar();
        return 0;
    }, new Fit{app, app_alive_flag()});
}

}  // namespace

void BrowserApp::build_window() {
    // ==================== TOP-LEVEL WINDOW ====================
    window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(reinterpret_cast<GtkWindow*>(window_), 0);  // no system title bar; the thin win-row below replaces it
    gtk_widget_set_name(window_, "horeyeus-window");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(window_), "PEROW");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(window_), 1360, 860);
    win_restore(window_);  // the size, place and maximized state of the last run
    // Remember them again after every change (debounced); the fullscreen flag keeps a fullscreen size out of the file.
    horeyeus_signal_connect(window_, "configure-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent*, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        win_geom().fullscreen = app->is_window_fullscreen_ || app->is_html_fullscreen_;
        win_schedule_save();
        return 0;
    }), this);
    horeyeus_signal_connect(window_, "window-state-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent*, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        win_geom().fullscreen = app->is_window_fullscreen_ || app->is_html_fullscreen_;
        win_schedule_save();
        return 0;
    }), this);
    // Refit the homebar and the tabs after every resize (deferred: changing visibility inside size-allocate is not allowed).
    horeyeus_signal_connect(window_, "size-allocate", reinterpret_cast<GCallback>(+[](GtkWidget*, void*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        if (app->homebar_fit_pending_) return;
        app->homebar_fit_pending_ = true;
        struct Fit { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; };
        g_idle_add(+[](gpointer p) -> gboolean {
            std::unique_ptr<Fit> f(static_cast<Fit*>(p));
            if (!f->alive || !f->alive->load()) return 0;
            f->app->homebar_fit_pending_ = false;
            f->app->fit_homebar_to_window();
            f->app->fit_tabs_to_window();
            return 0;
        }, new Fit{app, app_alive_flag()});
    }), this);
    gtk_window_set_icon_name(reinterpret_cast<GtkWindow*>(window_), "perow");

    fs::path exe = platform::executable_dir();
    for (const fs::path& p : {
             exe / "assets/perow-mark.svg",
             fs::path("assets/perow-mark.svg"),
             exe / "assets/perow.png",
             fs::path("assets/perow.png"),
             fs::path("assets/perow.svg")}) {
        std::error_code ec;
        if (fs::exists(p, ec)) {
            GError* e = nullptr;
            if (gtk_window_set_icon_from_file(reinterpret_cast<GtkWindow*>(window_), p.c_str(), &e)) break;
            if (e) g_error_free(e);
        }
    }
    // Closing a window that holds several tabs asks first (Settings: confirm closing many tabs). Not when the tabs
    // come back at the next start anyway. Returning TRUE keeps the window.
    horeyeus_signal_connect(window_, "delete-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent*, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        static bool asking = false;
        if (asking) return 1;  // a question is already open: a second close request must not close the window
        // Running downloads are asked about first, and that question replaces the one about tabs.
        if (close_guard::must_ask(close_guard::running(app->downloads_, g_download_private)))
            return app->may_stop_downloads() ? 0 : 1;  // `app` is not used after the dialog: it may be gone by now
        if (!app->config_.confirm_close_tabs || app->config_.restore_tabs || app->tabs_.size() < 2) return 0;
        asking = true;
        GtkWidget* dlg = gtk_dialog_new();
        gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg), "Close tabs");
        gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), reinterpret_cast<GtkWindow*>(app->window_));
        gtk_window_set_modal(reinterpret_cast<GtkWindow*>(dlg), 1);
        gtk_window_set_destroy_with_parent(reinterpret_cast<GtkWindow*>(dlg), 1);  // or it keeps the program running after a signal
        gtk_window_set_resizable(reinterpret_cast<GtkWindow*>(dlg), 0);
        GtkWidget* box = gtk_dialog_get_content_area(reinterpret_cast<GtkDialog*>(dlg));
        GtkWidget* lbl = gtk_label_new(("Close " + std::to_string(app->tabs_.size()) + " tabs?").c_str());
        GtkWidget* again = gtk_check_button_new_with_label("Don't ask again");
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), lbl, 0, 0, 12);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), again, 0, 0, 6);
        gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), "Cancel", 1);
        gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), "Close tabs", 2);
        gtk_dialog_set_default_response(reinterpret_cast<GtkDialog*>(dlg), 1);
        gtk_widget_show_all(box);
        g_object_ref(dlg);  // still valid to destroy below if it went with its window
        const gint answer = gtk_dialog_run(reinterpret_cast<GtkDialog*>(dlg));
        // Without the answer 2 the dialog may be gone together with its check box.
        const bool never_ask = answer == 2 && gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(again)) != 0;
        gtk_widget_destroy(dlg);
        g_object_unref(dlg);
        asking = false;
        if (answer != 2) return 1;  // cancelled or the dialog was dismissed: keep the window
        if (never_ask) { app->config_.confirm_close_tabs = false; app->config_.save(); }
        return 0;
    }), this);
    // Runs only when the handler above let the window close: write the geometry once more.
    horeyeus_signal_connect(window_, "delete-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent*, gpointer) -> gboolean {
        win_save_now();
        return 0;
    }), this);
    horeyeus_signal_connect(window_, "destroy", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer) {
        WinGeom& g = win_geom();  // the window is going away: no timer may read it afterwards
        if (g.timer) g_source_remove(g.timer);
        g.timer = 0;
        g.window = nullptr;
    }), this);
    horeyeus_signal_connect(window_, "destroy", reinterpret_cast<GCallback>(on_window_destroy), this);
    horeyeus_signal_connect(window_, "key-press-event", reinterpret_cast<GCallback>(on_window_key_press), this);
    horeyeus_signal_connect(window_, "key-release-event", reinterpret_cast<GCallback>(on_window_key_release), this);
    gtk_widget_add_events(window_, GDK_BUTTON_PRESS_MASK);
    horeyeus_signal_connect(window_, "button-press-event", reinterpret_cast<GCallback>(on_window_bar_press), this);
    // [tabs] B33 B52 A45: middle click and double click on empty tab strip space open a tab, right click lists recently closed tabs.
    g_signal_connect_data(window_, "button-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
        return static_cast<BrowserApp*>(d)->tab_strip_press(ev) ? 1 : 0;
    }), this, nullptr, 0);

    root_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(window_), root_box_);

    // ==================== TAB BAR ====================
    tab_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_name(tab_bar_, "tab-bar");

    tab_scroll_ = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(tab_scroll_),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    tab_row_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    tab_strip_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row_), tab_strip_, 0, 0, 0);
    // A box paints its children in order, so a dragged tab would slide under the tabs after it: paint it last.
    g_signal_connect_data(tab_strip_, "draw", reinterpret_cast<GCallback>(+[](GtkWidget* strip, cairo_t* cr, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app->tab_on_top_ || app->tab_slides_.empty()) return 0;
        GtkWidget* top = nullptr;
        for (const auto& t : app->tabs_) {
            if (t.get() == app->tab_on_top_) top = t->tab_box;
            else gtk_container_propagate_draw(reinterpret_cast<GtkContainer*>(strip), t->tab_box, cr);
        }
        if (top) gtk_container_propagate_draw(reinterpret_cast<GtkContainer*>(strip), top, cr);
        return 1;
    }), this, nullptr, 0);

    new_tab_btn_ = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(new_tab_btn_), "icon-btn");
    {
        // Plus icon; a "New tab" caption joins it in a vertical tab bar (see apply_beta_layout).
        GtkWidget* nbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(nbox), gtk_icons::make("plus"), 0, 0, 0);
        GtkWidget* ncap = gtk_label_new("New tab");
        gtk_widget_set_no_show_all(ncap, 1);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(nbox), ncap, 0, 0, 0);
        g_object_set_data(new_tab_btn_, "caption", ncap);
        gtk_widget_set_halign(nbox, GTK_ALIGN_CENTER);
        gtk_container_add(reinterpret_cast<GtkContainer*>(new_tab_btn_), nbox);
        gtk_widget_set_name(new_tab_btn_, "new-tab-btn");
        gtk_widget_set_halign(new_tab_btn_, GTK_ALIGN_START);
    }
    gtk_widget_set_tooltip_text(new_tab_btn_, "New Tab (Ctrl+T)");
    horeyeus_signal_connect(new_tab_btn_, "clicked", reinterpret_cast<GCallback>(on_new_tab_clicked), this);
    // [tabs] A45: right click on the + button lists the recently closed tabs.
    g_signal_connect_data(new_tab_btn_, "button-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        guint button = 0;
        gdk_event_get_button(ev, &button);
        if (button != 3 || !app_alive_flag() || !app_alive_flag()->load()) return 0;
        static_cast<BrowserApp*>(d)->show_recent_closed_menu(ev);
        return 1;
    }), this, nullptr, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row_), new_tab_btn_, 0, 0, 2);
    // [fix] item 8: the "v" button next to "+" opens the tab search popover (same as Ctrl+Shift+E). Built like the + button.
    {
        GtkWidget* sbtn = gtk_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(sbtn), "icon-btn");
        GtkWidget* sbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(sbox), gtk_label_new("\xE2\x96\xBE"), 0, 0, 0);
        gtk_widget_set_halign(sbox, GTK_ALIGN_CENTER);
        gtk_container_add(reinterpret_cast<GtkContainer*>(sbtn), sbox);
        gtk_widget_set_name(sbtn, "tab-search-btn");
        gtk_widget_set_halign(sbtn, GTK_ALIGN_START);
        gtk_widget_set_tooltip_text(sbtn, "Search tabs (Ctrl+Shift+E)");
        horeyeus_signal_connect(sbtn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            static_cast<BrowserApp*>(d)->toggle_tab_search();
        }), this);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row_), sbtn, 0, 0, 2);
        g_object_set_data(tab_row_, "tab-search-btn", sbtn);
    }

    gtk_container_add(reinterpret_cast<GtkContainer*>(tab_scroll_), tab_row_);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_bar_), tab_scroll_, 1, 1, 0);

    // Thin row above the tabs (always present, so the window can be dragged and maximized by its
    // double-click). The three window buttons inside it only when linux_window_buttons is on.
    win_row_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_name(win_row_, "win-row");
    if (config_.linux_window_buttons) {
        win_btns_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_name(win_btns_, "win-btns");
        gtk_widget_set_valign(win_btns_, GTK_ALIGN_CENTER);
        auto make_traffic = [this](const char* cls, const char* glyph, const char* tip, GCallback cb) {
            GtkWidget* b = gtk_button_new();
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "traffic");
            gtk_style_context_add_class(gtk_widget_get_style_context(b), cls);
            gtk_container_add(reinterpret_cast<GtkContainer*>(b), gtk_label_new(glyph));
            gtk_widget_set_tooltip_text(b, tip);
            horeyeus_signal_connect(b, "clicked", cb, window_);
            gtk_box_pack_start(reinterpret_cast<GtkBox*>(win_btns_), b, 0, 0, 0);
        };
        make_traffic("traffic-close", "×", "Close", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
            gtk_window_close(static_cast<GtkWindow*>(d));
        }));
        make_traffic("traffic-min", "−", "Minimize", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
            gtk_window_iconify(static_cast<GtkWindow*>(d));
        }));
        make_traffic("traffic-zoom", "+", "Maximize", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
            auto* w = static_cast<GtkWindow*>(d);
            if (gtk_window_is_maximized(w)) gtk_window_unmaximize(w); else gtk_window_maximize(w);
        }));
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(win_row_), win_btns_, 0, 0, 0);
    }
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), win_row_, 0, 1, 0);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), tab_bar_, 0, 1, 0);
    setup_tab_drop_target();

    // ==================== TOOLBAR AND ADDRESS BAR ====================
    home_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_set_name(home_bar_, "home-bar");

    // Toolbar buttons: one .icon-btn class; the cairo icon is remembered so it can be swapped later.
    auto make_plain = [](const char* icon, const char* tip, GCallback cb, gpointer self) {
        GtkWidget* b = gtk_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "icon-btn");
        if (icon[0] == '#') {  // "#:" = text-only button (the command-bar toggle)
            gtk_container_add(reinterpret_cast<GtkContainer*>(b), gtk_label_new(icon + 1));
        } else {
            GtkWidget* ic = gtk_icons::make(icon);
            g_object_set_data(b, "icon", ic);
            gtk_container_add(reinterpret_cast<GtkContainer*>(b), ic);
        }
        gtk_widget_set_tooltip_text(b, tip);
        horeyeus_signal_connect(b, "clicked", cb, self);
        return b;
    };
    // Icon + small count pill (privacy shield, downloads); the pill label is kept as "badge" data.
    auto make_icon_badge_btn = [](const char* icon, const char* name, const char* tip, GCallback cb, gpointer self) {
        GtkWidget* b = gtk_button_new();
        gtk_widget_set_name(b, name);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "icon-btn");
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
        GtkWidget* ic = gtk_icons::make(icon);
        GtkWidget* badge = gtk_label_new("");
        gtk_style_context_add_class(gtk_widget_get_style_context(badge), "badge");
        gtk_widget_set_no_show_all(badge, 1);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), ic, 0, 0, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), badge, 0, 0, 0);
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), box);
        g_object_set_data(b, "icon", ic);
        g_object_set_data(b, "badge", badge);
        gtk_widget_set_tooltip_text(b, tip);
        horeyeus_signal_connect(b, "clicked", cb, self);
        return b;
    };

    back_btn_ = make_plain("arrow-left", "Back (Alt+Left)", reinterpret_cast<GCallback>(on_back_clicked), this);
    forward_btn_ = make_plain("arrow-right", "Forward (Alt+Right)", reinterpret_cast<GCallback>(on_forward_clicked), this);
    reload_btn_ = make_plain("rotate-cw", "Reload / stop (Ctrl+R)", reinterpret_cast<GCallback>(on_reload_clicked), this);
    home_btn_ = make_plain("house", "Home", reinterpret_cast<GCallback>(on_home_clicked), this);

    sec_badge_ = gtk_label_new("Local");
    gtk_widget_set_name(sec_badge_, "sec-badge");
    gtk_widget_set_valign(sec_badge_, GTK_ALIGN_CENTER);
    // The badge opens the page info of the tab when clicked (a label takes no clicks, so it sits in a clear event box).
    g_sec_box = gtk_event_box_new();
    gtk_event_box_set_visible_window(g_sec_box, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(g_sec_box), sec_badge_);
    gtk_widget_add_events(g_sec_box, GDK_BUTTON_PRESS_MASK);
    gtk_widget_set_tooltip_text(g_sec_box, "Page info");
    g_signal_connect_data(g_sec_box, "button-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer, gpointer d) -> gboolean {
        static_cast<BrowserApp*>(d)->run_action("page_info");
        return 1;
    }), this, nullptr, 0);

    url_entry_ = gtk_entry_new();
    gtk_widget_set_name(url_entry_, "url-entry");
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(url_entry_),
                                   "Search or enter a web address");
    horeyeus_signal_connect(url_entry_, "activate", reinterpret_cast<GCallback>(on_url_activate), this);
    // Suggestions: the "changed" handler rebuilds the themed popover under the entry; picking a row opens it.
    horeyeus_signal_connect(url_entry_, "changed", reinterpret_cast<GCallback>(on_url_changed), this);
    // Right-click on the address bar: "Share page..." joins the standard entry actions (the toolbar button is gone).
    horeyeus_signal_connect(url_entry_, "populate-popup", reinterpret_cast<GCallback>(+[](GtkEntry*, GtkWidget* popup, gpointer d) {
        if (!popup || !g_type_check_instance_is_a(popup, gtk_menu_shell_get_type())) return;  // touch popovers are not menus
        auto* shell = reinterpret_cast<GtkMenuShell*>(popup);
        {   // [sugg] A35: "Paste and go" next to the stock Paste entry
            GtkWidget* pg = gtk_menu_item_new_with_label("Paste and go");
            g_signal_connect_data(pg, "activate", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer app) {
                static_cast<BrowserApp*>(app)->sugg_paste_and_go();
            }), d, nullptr, 0);
            gtk_widget_show(pg);
            gtk_menu_shell_append(shell, pg);
        }
        GtkWidget* sep = gtk_separator_menu_item_new();
        gtk_widget_show(sep);
        gtk_menu_shell_append(shell, sep);
        GtkWidget* mi = gtk_menu_item_new_with_label("Share page\xE2\x80\xA6");
        g_signal_connect_data(mi, "activate", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer app) {
            static_cast<BrowserApp*>(app)->share_current_url();
        }), d, nullptr, 0);
        gtk_widget_show(mi);
        gtk_menu_shell_append(shell, mi);
    }), this);
    // [sugg] A35: Ctrl+Shift+V in the address bar = Paste and go (the key has no other use; a handler of its own so the
    // suggestion key handler above stays untouched).
    horeyeus_signal_connect(url_entry_, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* event, gpointer d) -> gboolean {
        guint keyval = 0, state = 0;
        gdk_event_get_keyval(event, &keyval);
        gdk_event_get_state(event, &state);
        if ((state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK)) != (GDK_CONTROL_MASK | GDK_SHIFT_MASK) || gdk_keyval_to_lower(keyval) != 0x076) return 0;
        static_cast<BrowserApp*>(d)->sugg_paste_and_go();
        return 1;
    }), this);
    // Click the address bar when it is not already focused: select all its text (like other browsers), so a
    // click-then-type replaces the URL. Once focused, further clicks place the caret normally.
    horeyeus_signal_connect(url_entry_, "button-press-event",
                            reinterpret_cast<GCallback>(+[](GtkWidget* w, void*, gpointer) -> gboolean {
                                if (gtk_widget_has_focus(w)) return 0;  // already focused: normal caret click
                                gtk_widget_grab_focus(w);
                                gtk_editable_select_region(reinterpret_cast<GtkEditable*>(w), 0, -1);
                                return 1;  // consume so the click does not clear the fresh selection
                            }),
                            this);
    {
        // Suggestions: our own non-modal popover (same look as the menu popover), never a stock GtkEntryCompletion.
        url_suggest_pop_ = gtk_popover_new(url_entry_);
        auto* pop = reinterpret_cast<GtkPopover*>(url_suggest_pop_);
        GtkStyleContext* pctx = gtk_widget_get_style_context(url_suggest_pop_);
        gtk_style_context_add_class(pctx, "menu-popover");
        gtk_style_context_add_class(pctx, "suggest-popover");
        gtk_popover_set_position(pop, GTK_POS_BOTTOM);
        gtk_popover_set_modal(pop, 0);  // no grab: the keyboard stays in the entry
        url_suggest_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_container_add(reinterpret_cast<GtkContainer*>(url_suggest_pop_), url_suggest_box_);
        horeyeus_signal_connect(url_entry_, "key-press-event", reinterpret_cast<GCallback>(on_url_key_press), this);
        horeyeus_signal_connect(url_entry_, "focus-out-event", reinterpret_cast<GCallback>(on_url_focus_out), this);
    }

    bookmark_btn_ = make_plain("bookmark", "Bookmark this page (Ctrl+D)",
                               reinterpret_cast<GCallback>(on_bookmark_clicked), this);

    // Hidden until the first download exists (update_downloads_button shows it).
    downloads_btn_ = make_icon_badge_btn("download", "downloads-btn", "Downloads (Ctrl+J)",
                                         reinterpret_cast<GCallback>(on_downloads_btn_clicked), this);
    gtk_widget_set_no_show_all(downloads_btn_, 1);
    gtk_widget_hide(downloads_btn_);

    // Share lives in the menu and the address-bar context menu now; the widget stays (never shown) so the
    // toolbar arrangement code keeps working.
    share_btn_ = make_plain("share", "Share page", reinterpret_cast<GCallback>(on_share_btn_clicked), this);
    gtk_widget_set_name(share_btn_, "share-btn");
    gtk_widget_set_no_show_all(share_btn_, 1);
    gtk_widget_hide(share_btn_);

    passwords_btn_ = make_plain("key", "Password manager",
                                reinterpret_cast<GCallback>(on_passwords_btn_clicked), this);

    ai_btn_ = make_plain("sparkles", "PEROW AI", reinterpret_cast<GCallback>(on_ai_btn_clicked), this);

    privacy_btn_ = make_icon_badge_btn("shield", "privacy-btn", "Privacy shield: trackers 0, cookies 0",
                                       reinterpret_cast<GCallback>(on_privacy_btn_clicked), this);

    cmd_toggle_btn_ = make_plain("#:", "Open command prompt (optional setting)",
                                 reinterpret_cast<GCallback>(on_cmd_btn_clicked), this);

    settings_btn_ = make_plain("sliders", "Settings (Ctrl+,)",
                               reinterpret_cast<GCallback>(on_settings_btn_clicked), this);

    extensions_btn_ = make_plain("puzzle", "Extensions", reinterpret_cast<GCallback>(on_extensions_btn_clicked), this);
    gtk_widget_set_name(extensions_btn_, "extensions-btn");

    menu_btn_ = make_plain("ellipsis-vertical", "Menu", reinterpret_cast<GCallback>(on_menu_btn_clicked), this);
    gtk_widget_set_name(menu_btn_, "menu-btn");

    menu_popover_ = gtk_popover_new(menu_btn_);
    gtk_style_context_add_class(gtk_widget_get_style_context(menu_popover_), "menu-popover");
    gtk_popover_set_position(reinterpret_cast<GtkPopover*>(menu_popover_), GTK_POS_BOTTOM);
    menu_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(menu_box_, 6);
    gtk_widget_set_margin_end(menu_box_, 6);
    gtk_widget_set_margin_top(menu_box_, 6);
    gtk_widget_set_margin_bottom(menu_box_, 6);
    gtk_container_add(reinterpret_cast<GtkContainer*>(menu_popover_), menu_box_);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), back_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), forward_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), reload_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), home_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), sec_w(sec_badge_), 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), url_entry_, 1, 1, 2);
    // [keys] B60: zoom chip right of the address bar, shown only while the tab's zoom differs from the default. It reuses the
    // address bar's "sec-badge" look (same widget name) and click-to-reset like Ctrl+0.
    g_zoom_chip = gtk_label_new("");
    gtk_widget_set_name(g_zoom_chip, "sec-badge");
    gtk_widget_set_valign(g_zoom_chip, GTK_ALIGN_CENTER);
    g_zoom_box = gtk_event_box_new();
    gtk_event_box_set_visible_window(g_zoom_box, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(g_zoom_box), g_zoom_chip);
    gtk_widget_add_events(g_zoom_box, GDK_BUTTON_PRESS_MASK);
    gtk_widget_set_tooltip_text(g_zoom_box, "Zoom level: click to reset (Ctrl+0)");
    g_signal_connect_data(g_zoom_box, "button-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer, gpointer d) -> gboolean {
        static_cast<BrowserApp*>(d)->run_action("zoom_reset");
        return 1;
    }), this, nullptr, 0);
    gtk_widget_set_no_show_all(g_zoom_box, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), g_zoom_box, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), bookmark_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), downloads_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), share_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), passwords_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), ai_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), privacy_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), cmd_toggle_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), settings_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), extensions_btn_, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(home_bar_), menu_btn_, 0, 0, 0);

    // Flexible spacers for the beta "centered" toolbar; hidden (zero width) otherwise.
    tb_spacer_l_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    tb_spacer_r_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(home_bar_), tb_spacer_l_, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(home_bar_), tb_spacer_r_, 0, 0, 0);

    // The bar sits in a scroller without scrollbars: the window may get narrower than the bar's minimum,
    // so its real width reaches fit_homebar_to_window(), which then hides buttons that no longer fit.
    home_bar_scroll_ = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(home_bar_scroll_), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    gtk_container_add(reinterpret_cast<GtkContainer*>(home_bar_scroll_), home_bar_);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), home_bar_scroll_, 0, 1, 0);

    // ==================== BOOKMARKS BAR ====================
    // Packed right after the toolbar scroller (apply_bookmarks_bar keeps it there when tabs move); hidden unless the
    // setting is on. Its own scroller lets the window get narrower than all the bookmarks together.
    bm_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_set_name(bm_bar_, "bookmarks-bar");
    bm_bar_scroll_ = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(bm_bar_scroll_), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    gtk_container_add(reinterpret_cast<GtkContainer*>(bm_bar_scroll_), bm_bar_);
    gtk_widget_set_no_show_all(bm_bar_scroll_, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), bm_bar_scroll_, 0, 1, 0);
    horeyeus_signal_connect(bm_bar_scroll_, "size-allocate", reinterpret_cast<GCallback>(+[](GtkWidget*, void* alloc, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        // Only a new width needs a new fit; a fit itself never changes the scroller's width (no resize loop).
        if (static_cast<GtkAllocation*>(alloc)->width != app->bm_fit_width_) bm_schedule_fit(app);
    }), this);
    rebuild_bookmarks_bar();

    load_bar_ = gtk_progress_bar_new();
    gtk_widget_set_name(load_bar_, "load-bar");
    gtk_widget_set_size_request(load_bar_, -1, 3);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), load_bar_, 0, 1, 0);

    // ==================== SITE-MODE BAR ====================
    // Site-mode bar: asks how a never-visited site should open (typed links only).
    site_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(site_bar_, "site-bar");
    site_bar_lbl_ = gtk_label_new("");
    gtk_widget_set_name(site_bar_lbl_, "site-bar-lbl");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(site_bar_lbl_), 0.0f);
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(site_bar_lbl_), 3);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(site_bar_), site_bar_lbl_, 1, 1, 0);
    struct SiteBtn { BrowserApp* app; const char* mode; };
    for (auto [label, mode, tip] : {std::tuple<const char*, const char*, const char*>{"Always isolated", "iso", "Open this site in its own isolated container, now and every time (1)"},
                                    {"Always Tor", "tor", "Open this site over Tor, now and every time (2)"},
                                    {"Neither (standard)", "std", "Open normally and remember it as a standard site (Enter)"}}) {
        GtkWidget* b = gtk_button_new_with_label(label);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        gtk_widget_set_tooltip_text(b, tip);
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            auto* sb = static_cast<SiteBtn*>(d);
            sb->app->answer_site_mode_bar(sb->mode);
        }), new SiteBtn{this, mode}, +[](gpointer d, void*) { delete static_cast<SiteBtn*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(site_bar_), b, 0, 0, 0);
    }
    site_bar_noask_ = gtk_check_button_new_with_label("Don't ask again");
    gtk_widget_set_name(site_bar_noask_, "site-bar-noask");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(site_bar_), site_bar_noask_, 0, 0, 0);
    GtkWidget* site_x = gtk_button_new_with_label("x");
    gtk_style_context_add_class(gtk_widget_get_style_context(site_x), "plain-btn");
    gtk_widget_set_tooltip_text(site_x, "Cancel (Esc)");
    horeyeus_signal_connect(site_x, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        static_cast<BrowserApp*>(d)->answer_site_mode_bar("cancel");
    }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(site_bar_), site_x, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), site_bar_, 0, 1, 0);

    // ==================== SPLIT WORKSPACE ====================
    // content_row_ is a plain horizontal wrapper; the beta "left" tab placement packs the tab bar
    // in front of paned_ here. With the classic layout it only ever holds paned_.
    content_row_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(content_row_, 1);
    gtk_widget_set_vexpand(content_row_, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(root_box_), content_row_, 1, 1, 0);

    paned_ = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(paned_, 1);
    gtk_widget_set_vexpand(paned_, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(content_row_), paned_, 1, 1, 0);

    workspace_paned_ = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(workspace_paned_, 1);
    gtk_widget_set_vexpand(workspace_paned_, 1);

    notebook_ = gtk_notebook_new();
    gtk_widget_set_hexpand(notebook_, 1);
    gtk_widget_set_vexpand(notebook_, 1);
    gtk_notebook_set_show_tabs(reinterpret_cast<GtkNotebook*>(notebook_), 0);
    gtk_notebook_set_show_border(reinterpret_cast<GtkNotebook*>(notebook_), 0);
    // [keys] A31: the page area sits in an overlay so the hovered link address can float bottom-left without moving the page.
    // Its look is the existing toast bar (same widget names, so the same CSS rules); it is a small box, not full width.
    GtkWidget* page_overlay = gtk_overlay_new();
    gtk_widget_set_hexpand(page_overlay, 1);
    gtk_widget_set_vexpand(page_overlay, 1);
    gtk_container_add(reinterpret_cast<GtkContainer*>(page_overlay), notebook_);
    g_link_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_name(g_link_bar, "toast-bar");
    gtk_widget_set_halign(g_link_bar, GTK_ALIGN_START);
    gtk_widget_set_valign(g_link_bar, GTK_ALIGN_END);
    g_link_lbl = gtk_label_new("");
    gtk_widget_set_name(g_link_lbl, "toast-lbl");
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(g_link_lbl), 2);  // middle, in case the text is still wider than the page
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(g_link_bar), g_link_lbl, 0, 0, 0);
    gtk_widget_show(g_link_lbl);
    gtk_widget_set_no_show_all(g_link_bar, 1);
    gtk_overlay_add_overlay(page_overlay, g_link_bar);
    gtk_overlay_set_overlay_pass_through(page_overlay, g_link_bar, 1);
    horeyeus_signal_connect(notebook_, "hide", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer o) { gtk_widget_hide(static_cast<GtkWidget*>(o)); }), page_overlay);
    horeyeus_signal_connect(notebook_, "show", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer o) { gtk_widget_show(static_cast<GtkWidget*>(o)); }), page_overlay);
    gtk_paned_pack1(reinterpret_cast<GtkPaned*>(workspace_paned_), page_overlay, 1, 1);

    split_container_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_name(split_container_, "split-container");
    split_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(split_bar_, "split-bar");
    split_title_lbl_ = gtk_label_new("SPLIT VIEW");
    gtk_widget_set_name(split_title_lbl_, "split-title");
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(split_title_lbl_), 3);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(split_title_lbl_), 0.0f);
    GtkWidget* swap_btn = make_plain("SWAP", "Swap split tabs",
                                     reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                         static_cast<BrowserApp*>(d)->swap_split_tabs();
                                     }), this);
    GtkWidget* unsplit_btn = make_plain("UNSPLIT", "Exit split-screen mode",
                                        reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                            static_cast<BrowserApp*>(d)->close_split_screen();
                                        }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_bar_), split_title_lbl_, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(split_bar_), unsplit_btn, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(split_bar_), swap_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_container_), split_bar_, 0, 1, 0);

    split_web_holder_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(split_web_holder_, 1);
    gtk_widget_set_vexpand(split_web_holder_, 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(split_container_), split_web_holder_, 1, 1, 0);

    gtk_paned_pack2(reinterpret_cast<GtkPaned*>(workspace_paned_), split_container_, 1, 1);
    gtk_paned_pack1(reinterpret_cast<GtkPaned*>(paned_), workspace_paned_, 1, 1);

    // ==================== PRIVACY PANEL ====================
    privacy_panel_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_name(privacy_panel_, "privacy-panel");
    gtk_widget_set_size_request(privacy_panel_, 380, -1);

    GtkWidget* hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_name(hdr, "privacy-header");
    GtkWidget* title = gtk_label_new("PEROW // SHIELD");
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "panel-title");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(title), 0.0f);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(hdr), title, 1, 1, 0);

    GtkWidget* close_btn = gtk_button_new_with_label("X");
    gtk_style_context_add_class(gtk_widget_get_style_context(close_btn), "plain-btn");
    horeyeus_signal_connect(close_btn, "clicked",
                            reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                                static_cast<BrowserApp*>(d)->close_privacy_panel();
                            }), this);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(hdr), close_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_panel_), hdr, 0, 1, 0);

    GtkWidget* sc = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(sc),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    privacy_body_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_add(reinterpret_cast<GtkContainer*>(sc), privacy_body_box_);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_panel_), sc, 1, 1, 0);

    GtkWidget* creator_lbl = gtk_label_new("PEROW // by roman a. s. arco");
    gtk_style_context_add_class(gtk_widget_get_style_context(creator_lbl), "panel-meta");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(creator_lbl), 1.0f);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(privacy_panel_), creator_lbl, 0, 1, 0);

    gtk_paned_pack2(reinterpret_cast<GtkPaned*>(paned_), privacy_panel_, 0, 1);

    // ==================== FIND, TOAST AND COMMAND BARS ====================
    find_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    gtk_widget_set_name(find_bar_, "find-bar");
    GtkWidget* flbl = gtk_label_new("FIND:");
    find_entry_ = gtk_entry_new();
    gtk_widget_set_name(find_entry_, "find-entry");
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(find_entry_),
                                   "Search text on page (Enter=next, Shift+Enter=previous, Esc=close)...");
    horeyeus_signal_connect(find_entry_, "changed", reinterpret_cast<GCallback>(on_find_changed), this);
    horeyeus_signal_connect(find_entry_, "key-press-event", reinterpret_cast<GCallback>(on_find_key_press), this);
    GtkWidget* fprev = make_plain("PREV", "Previous match", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->find_entry_));
        app->find_in_page(t ? t : "", false, true);
    }), this);
    GtkWidget* fnext = make_plain("NEXT", "Next match", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->find_entry_));
        app->find_in_page(t ? t : "", true, false);
    }), this);
    GtkWidget* fcls = make_plain("X", "Close find bar", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        static_cast<BrowserApp*>(d)->close_find_bar();
    }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), flbl, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), find_entry_, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), fprev, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), fnext, 0, 0, 0);
    g_find.count_label = gtk_label_new("");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), g_find.count_label, 0, 0, 4);
    g_find.case_btn = gtk_check_button_new_with_label("Aa");
    gtk_widget_set_tooltip_text(g_find.case_btn, "Match case");
    horeyeus_signal_connect(g_find.case_btn, "toggled", reinterpret_cast<GCallback>(+[](GtkToggleButton*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->find_entry_));
        app->find_in_page(t ? t : "", true, false);  // the options changed: a fresh search
    }), this);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), g_find.case_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(find_bar_), fcls, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(root_box_), find_bar_, 0, 1, 0);

    toast_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(toast_bar_, "toast-bar");
    toast_lbl_ = gtk_label_new("");
    gtk_widget_set_name(toast_lbl_, "toast-lbl");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(toast_lbl_), 0.0f);
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(toast_lbl_), 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(toast_bar_), toast_lbl_, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(root_box_), toast_bar_, 0, 1, 0);

    cmd_bar_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(cmd_bar_, "cmd-bar");
    GtkWidget* prefix = gtk_label_new(":");
    gtk_widget_set_name(prefix, "cmd-prefix");
    cmd_entry_ = gtk_entry_new();
    gtk_widget_set_name(cmd_entry_, "cmd-entry");
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(cmd_entry_),
                                   "s | rt | rc | c | isolate | tiso | tor | tortab | js | scale <pct> | theme | q");
    horeyeus_signal_connect(cmd_entry_, "activate", reinterpret_cast<GCallback>(on_cmd_activate), this);
    horeyeus_signal_connect(cmd_entry_, "key-press-event", reinterpret_cast<GCallback>(on_cmd_key_press), this);
    GtkWidget* hint = gtk_label_new("[isolate  tor/tortab  js  scale  s/rt/rc/c  theme  q]");
    gtk_widget_set_name(hint, "cmd-hint");

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(cmd_bar_), prefix, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(cmd_bar_), cmd_entry_, 1, 1, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(cmd_bar_), hint, 0, 0, 0);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(root_box_), cmd_bar_, 0, 1, 0);

    // ==================== INITIAL VISIBILITY ====================
    gtk_widget_show_all(window_);
    apply_bookmarks_bar();  // the bar is no_show_all: shown only when the setting is on
    // A few seconds after the window is up: fetch the icons of bookmarks that have none yet (not blocking startup).
    g_timeout_add(4000, +[](gpointer d) -> gboolean {
        std::unique_ptr<std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>> p(
            static_cast<std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>*>(d));
        if (p->second && p->second->load()) p->first->fetch_missing_bookmark_icons();
        return 0;
    }, new std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>(this, app_alive_flag()));
    // [life] B92: offer the tabs of a crashed window, write this window's lock, and keep it in step with the open tabs.
    life_recovery_start();
    g_timeout_add(20000, +[](gpointer d) -> gboolean {
        auto* p = static_cast<std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>*>(d);
        if (!p->second || !p->second->load()) { delete p; return 0; }
        p->first->life_recovery_write(false);
        return 1;
    }, new std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>(this, app_alive_flag()));
    // [data] A59: crash-safe autosave once a minute (http/https tabs of normal tabs only), while ui_data::autosave_wanted(cfg).
    // Recovery on the next start (B92, coder `life`) reads it back with last_autosave(sessions_dir()).
    g_timeout_add(60000, +[](gpointer d) -> gboolean {
        auto* p = static_cast<std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>*>(d);
        if (!p->second || !p->second->load()) { delete p; return 0; }  // the browser is gone: stop the timer
        BrowserApp* app = p->first;
        if (!ui_data::autosave_wanted(app->config_)) return 1;
        std::vector<SessionTab> tabs;
        for (const auto& t : app->tabs_) {
            if (!t->web_view || t->udp) continue;
            if (!ui_data::autosave_tab_storable(t->uri, t->isolated, t->tor_enabled || app->config_.tor_whole_browser)) continue;
            if (!session_url_ok(t->uri)) continue;
            tabs.push_back({t->uri, t->title.size() > 300 ? t->title.substr(0, 300) : t->title, t->pinned});
        }
        autosave_session(sessions_dir(), tabs);
        return 1;
    }, new std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>(this, app_alive_flag()));
    // Memory saver (Settings -> Browsing): once a minute, background web tabs idle for the chosen time are unloaded.
    g_timeout_add(60000, +[](gpointer d) -> gboolean {
        auto* p = static_cast<std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>*>(d);
        if (!p->second || !p->second->load()) { delete p; return 0; }  // the browser is gone: stop the timer
        BrowserApp* app = p->first;
        const int64_t now = memory_saver_now();
        const int minutes = app->config_.unload_idle_tabs_minutes;
        std::vector<port::TabActivity> acts;
        std::vector<BrowserTab*> by_id;  // TabActivity::id - 1
        for (const auto& t : app->tabs_) {
            if (!t->web_view) continue;
            TabExtra& ex = tab_extra(t->web_view);
            if (t.get() == app->current_tab_) { ex.last_active = now; if (ex.sleeping) memory_saver_wake(t.get()); }
            if (ex.last_active == 0) ex.last_active = now;
            if (!UserConfig::valid_unload_idle_minutes(minutes) || minutes <= 0) continue;
            // Never: goudp:// tabs, isolated and Tor tabs (their session lives only in the view), built-in pages, a page that is
            // loading, the split-screen pane or a view in full screen.
            if (t->udp || t->isolated || t->tor_enabled || !is_web_uri(t->uri) || t.get() == app->split_tab_ ||
                t->web_view == app->fullscreen_view_ || webkit_web_view_is_loading(t->web_view)) continue;
            port::TabActivity a;
            a.id = by_id.size() + 1;
            a.last_active = ex.last_active;
            a.pinned = t->pinned;
            a.playing_audio = webkit_web_view_is_playing_audio(t->web_view) != 0;
            a.loaded = !ex.sleeping;
            a.is_current = (t.get() == app->current_tab_);
            acts.push_back(a);
            by_id.push_back(t.get());
        }
        for (uint64_t id : port::tabs_to_unload(acts, now, minutes)) {
            if (id == 0 || id > by_id.size()) continue;
            BrowserTab* t = by_id[id - 1];
            // A page with typed-in text stays loaded (see memory_saver_unsaved_js).
            eval_js_bool(t->web_view, memory_saver_unsaved_js(), [app](WebKitWebView* view, bool unsaved) {
                if (unsaved) return;
                BrowserTab* tab = nullptr;
                for (const auto& x : app->tabs_) if (x->web_view == view) { tab = x.get(); break; }
                if (!tab || tab == app->current_tab_ || tab == app->split_tab_ || tab->pinned || tab->isolated || tab->tor_enabled || tab->udp ||
                    !is_web_uri(tab->uri) || webkit_web_view_is_playing_audio(view) || webkit_web_view_is_loading(view)) return;
                memory_saver_put_to_sleep(tab);
            });
        }
        return 1;
    }, new std::pair<BrowserApp*, std::shared_ptr<std::atomic<bool>>>(this, app_alive_flag()));
    if (const char* om = std::getenv("HOREYEUS_OPEN_MENU_AT_START"); om && om[0] == '1') {
        // Screenshot helper: pop the three-dots menu open shortly after start.
        struct Open { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; };
        g_timeout_add(2500, +[](gpointer d) -> gboolean {
            std::unique_ptr<Open> o(static_cast<Open*>(d));
            if (o->alive && o->alive->load()) o->app->open_three_dots_menu();
            return 0;
        }, new Open{this, app_alive_flag()});
    }
    if (!config_.vim_mode_enabled && cmd_toggle_btn_) gtk_widget_hide(cmd_toggle_btn_);
    if (!config_.password_manager_enabled && passwords_btn_) gtk_widget_hide(passwords_btn_);
    gtk_widget_hide(load_bar_);
    gtk_widget_hide(split_container_);
    gtk_widget_hide(privacy_panel_);
    gtk_widget_hide(find_bar_);
    gtk_widget_hide(cmd_bar_);
    gtk_widget_hide(site_bar_);
    gtk_widget_hide(toast_bar_);
    gtk_widget_hide(tb_spacer_l_);
    gtk_widget_hide(tb_spacer_r_);
    apply_beta_layout();
}

// ==================== MAIN LOOP AND TAB WEB VIEW REBUILD ====================
extern volatile std::sig_atomic_t g_shutdown_requested;
void BrowserApp::run() {
    shutdown_timer_id_ = g_timeout_add(100, +[](gpointer d)->gboolean {
        auto* app=static_cast<BrowserApp*>(d);
        if(g_shutdown_requested) {app->shutdown_timer_id_=0;gtk_widget_destroy(app->window_);return 0;}
        return 1;
    },this);
    gtk_main();
}

// [life] A44: page context menu. Entries are added after WebKit's own: on a link "Open Link in New Tab" (keeps the privacy mode
// of the tab) and "Open Link in Isolated Tab"; on selected text "Search <engine> for "..."" (at most 200 characters; the text
// in the label is plain, short and without underscores); on the bare page "View Page Source" and "Page Info".
namespace {
struct LifeMenuAct {
    BrowserApp* app;
    WebKitWebView* view;
    std::shared_ptr<std::atomic<bool>> alive;
    int kind;  // 0 link in tab, 1 link isolated, 2 search, 3 source, 4 page info
    std::string text;
    std::shared_ptr<std::string> pre;  // [fix4] 1: kind 2 only, the selection asked for (async) when the menu opened
};
std::vector<GSimpleAction*> g_life_menu_actions;  // one menu at a time; released when the next menu opens

}  // namespace

void BrowserApp::life_extend_context_menu(WebKitWebView* view, WebKitContextMenu* menu, WebKitHitTestResult* hit) {
    BrowserApp* app = this;
    if (!menu || !hit || !view) return;
    auto life_menu_add = [&](const std::string& label, int kind, const std::string& text, std::shared_ptr<std::string> pre = nullptr) {
        // [fix2] 1: WebKit resolves a GAction menu item by its NAME, so every entry needs its own name
        // (one shared name made every entry run the last one registered).
        static unsigned life_menu_seq = 0;
        const std::string action_name = "perow-life-" + std::to_string(++life_menu_seq);
        GSimpleAction* action = g_simple_action_new(action_name.c_str(), nullptr);
        auto* act = new LifeMenuAct{app, view, app_alive_flag(), kind, text, std::move(pre)};
        g_signal_connect_data(action, "activate", reinterpret_cast<GCallback>(+[](GSimpleAction*, GVariant*, gpointer d) {
            auto* a = static_cast<LifeMenuAct*>(d);
            if (!a->alive || !a->alive->load()) return;
            BrowserApp* app = a->app;
            BrowserTab* src = nullptr;
            for (const auto& t : app->tabs_) if (t->web_view == a->view) { src = t.get(); break; }
            if (!src) return;
            if (a->kind == 3 || a->kind == 4) {
                app->select_tab(src);
                app->run_action(a->kind == 3 ? "view_source" : "page_info");
                return;
            }
            const ui_life::TabMode m = ui_life::inherited_tab_mode(src->isolated, src->tor_enabled, app->config_.tor_whole_browser);
            if (a->kind == 0 || a->kind == 1) {
                if (!is_web_uri(a->text)) return;
                app->open_link_tab(src, a->text, false, m.isolated || a->kind == 1, m.tor);
                app->show_status_toast(a->kind == 1 ? "Link opened in an isolated tab." : "Link opened in a new tab.", 2500);
            } else if (a->kind == 2) {
                // [fix4] 1: the selection is read now (async, no nested main loop); the new tab takes the mode of the source tab.
                BrowserTab* st = src;
                WebKitWebView* sv = a->view;
                auto pre = a->pre;
                eval_js_text(sv, ui_fix4::selection_js(), [app, st, sv, pre](WebKitWebView*, bool has, std::string text) {
                    if (!app->tab_alive(st) || st->web_view != sv) return;
                    const std::string q = ui_fix4::pick_search_phrase(has, text, pre ? *pre : std::string());
                    if (q.empty()) return;
                    const ui_life::TabMode mm = ui_life::inherited_tab_mode(st->isolated, st->tor_enabled, app->config_.tor_whole_browser);
                    app->open_link_tab(st, app->config_.search_url_for(url_encode(q)), true, mm.isolated, mm.tor);
                });
            }
        }), act, +[](gpointer d, void*) { delete static_cast<LifeMenuAct*>(d); }, 0);
        webkit_context_menu_append(menu, webkit_context_menu_item_new_from_gaction(reinterpret_cast<GAction*>(action), label.c_str(), nullptr));
        g_life_menu_actions.push_back(action);
    };
    BrowserTab* src = nullptr;
    for (const auto& t : app->tabs_) if (t->web_view == view) { src = t.get(); break; }
    if (!src || src->udp) return;  // goudp:// apps keep the plain menu
    for (GSimpleAction* a : g_life_menu_actions) g_object_unref(a);  // the previous menu is gone
    g_life_menu_actions.clear();
    const bool link = webkit_hit_test_result_context_is_link(hit) != 0;
    const bool editable = webkit_hit_test_result_context_is_editable(hit) != 0;
    const bool selection = webkit_hit_test_result_context_is_selection(hit) != 0;
    std::string link_uri;
    if (link) {
        const gchar* lu = webkit_hit_test_result_get_link_uri(hit);
        if (lu && std::strlen(lu) <= 4096 && is_web_uri(lu)) link_uri = lu;
    }
    // [fix4] 1: no nested main loop here (it ate the button release and the menu never showed on a quick click). The entry is
    // added whenever the hit test says "selection"; the text is read when the entry is used.
    const bool search = selection;
    const bool bare = !link && !editable && !search && !selection;
    if (link_uri.empty() && !search && !bare) return;
    webkit_context_menu_append(menu, webkit_context_menu_item_new_separator());
    if (!link_uri.empty()) {
        life_menu_add("Open Link in New Tab", 0, link_uri);
        life_menu_add("Open Link in Isolated Tab", 1, link_uri);
    }
    if (search) {
        auto pre = std::make_shared<std::string>();
        life_menu_add(ui_fix4::search_selection_generic_label(app->config_.search_engine, app->config_.custom_search_url), 2, "", pre);
        // A copy of the selection, asked for without waiting, in case the page clears it before the entry is used.
        eval_js_text(view, ui_fix4::selection_js(), [pre](WebKitWebView*, bool has, std::string text) { if (has) *pre = ui_life::clean_selection(text); });
    }
    if (bare) {
        life_menu_add("View Page Source", 3, "");
        life_menu_add("Page Info", 4, "");
    }
}

void BrowserApp::rebuild_tab_webview(BrowserTab* tab, bool want_isolated, bool want_tor) {
    if (!tab) return;
    if (is_html_fullscreen_ && tab->web_view == fullscreen_view_) leave_media_fullscreen(false);
    bool was_split = (tab == split_tab_);
    if (was_split) close_split_screen();
    std::string target_url = tab->uri.empty() ? "perow://home/" : tab->uri;

    go_udp_stop(tab->udp, want_tor || config_.tor_whole_browser);
    tab->udp.reset();

    // Remove old WebView page if present
    if (tab->web_view && passkeys_) passkeys_->forget_view(tab->web_view);
    if (tab->web_view) {
        gint old_page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                              reinterpret_cast<GtkWidget*>(tab->web_view));
        if (old_page >= 0) gtk_notebook_remove_page(reinterpret_cast<GtkNotebook*>(notebook_), old_page);
        tab->web_view = nullptr;
    }
    release_tab_context(tab);

    tab->isolated = want_isolated || want_tor;
    tab->tor_enabled = want_tor;

    WebKitWebContext* ctx_to_use = web_ctx_;
    if (tab->isolated) {
        tab->own_wdm = webkit_website_data_manager_new_ephemeral();
        webkit_website_data_manager_set_itp_enabled(tab->own_wdm, 1);
        if (tab->tor_enabled || config_.tor_whole_browser) {
            apply_tor_proxy_to_wdm(tab->own_wdm, true, active_tor_proxy_uri_);
        } else {
            apply_tor_proxy_to_wdm(tab->own_wdm, false, active_tor_proxy_uri_);
        }
        tab->own_ctx = webkit_web_context_new_with_website_data_manager(tab->own_wdm);
        webkit_web_context_set_favicon_database_directory(tab->own_ctx, privacy_.private_favicon_dir().c_str());
        apply_spell_to_context(tab->own_ctx, config_);
        webkit_web_context_set_cache_model(tab->own_ctx, WEBKIT_CACHE_MODEL_WEB_BROWSER);
        webkit_web_context_register_uri_scheme(tab->own_ctx, "perow", on_horeyeus_scheme, this, nullptr);
        webkit_security_manager_register_uri_scheme_as_secure(webkit_web_context_get_security_manager(tab->own_ctx), "goudp");
        register_go_runtime_scheme(tab->own_ctx);
        horeyeus_signal_connect(tab->own_ctx, "download-started", reinterpret_cast<GCallback>(on_download_started), this);
        ctx_to_use = tab->own_ctx;
    }

    tab->content_manager = webkit_user_content_manager_new();
    webkit_user_content_manager_register_script_message_handler(tab->content_manager, "horeyeus");
    horeyeus_signal_connect(tab->content_manager, "script-message-received::horeyeus", reinterpret_cast<GCallback>(on_script_message), this);
    if (passkeys_) passkeys_->attach(tab->content_manager);
    // Only goudp:// pages get this handler registered, see load_uri_in_tab.
    horeyeus_signal_connect(tab->content_manager, "script-message-received::horeyeusgoudp",
        reinterpret_cast<GCallback>(+[](WebKitUserContentManager* manager, WebKitJavascriptResult* res, gpointer data) {
            auto* app = static_cast<BrowserApp*>(data);
            JSCValue* val = res ? webkit_javascript_result_get_js_value(res) : nullptr;
            if (!val || !jsc_value_is_string(val)) return;
            for (const auto& t : app->tabs_) {
                if (t->content_manager != manager) continue;
                if (!t->udp || !t->web_view) return;
                const char* page = webkit_web_view_get_uri(t->web_view);
                if (!page || !is_goudp_url(page) || (!t->udp->url.empty() && t->udp->url != page)) return;
                gchar* text = jsc_value_to_string(val);
                const std::string message = text ? text : "";
                if (text) g_free(text);
                if (message == "ready" && !t->tor_enabled && !app->config_.tor_whole_browser)
                    go_udp_start(t->udp, UserConfig::data_root_dir(), t->isolated);
                else if (message.rfind("send ", 0) == 0) go_udp_write(t->udp, "MSG", message.substr(5));
                else if (message.rfind("save ", 0) == 0) go_udp_write(t->udp, "SAVE", message.substr(5));
                else if (message.rfind("dgram ", 0) == 0) go_udp_write(t->udp, "DGRAM", message.substr(6));
                return;
            }
        }), this);
    rebuild_user_scripts();
    tab->web_view = reinterpret_cast<WebKitWebView*>(
        g_object_new(webkit_web_view_get_type(),
                     "web-context", ctx_to_use,
                     "user-content-manager", tab->content_manager,
                     nullptr));

    WebKitSettings* settings = webkit_web_view_get_settings(tab->web_view);
    if (settings) {
        apply_media_settings(settings);
        keys_apply_view_settings(settings);  // [keys] A85 / A87
        webkit_settings_set_user_agent(settings, build_user_agent().c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(settings, config_.allow_popups ? 1 : 0);
    }
    webkit_web_view_set_zoom_level(tab->web_view, std::clamp(tab->zoom_level * config_.ui_scale, 0.5, 3.0));
    gtk_widget_set_hexpand(reinterpret_cast<GtkWidget*>(tab->web_view), 1);
    gtk_widget_set_vexpand(reinterpret_cast<GtkWidget*>(tab->web_view), 1);

    gtk_notebook_append_page(reinterpret_cast<GtkNotebook*>(notebook_),
                             reinterpret_cast<GtkWidget*>(tab->web_view), nullptr);
    gtk_widget_show(reinterpret_cast<GtkWidget*>(tab->web_view));

    horeyeus_signal_connect(tab->web_view, "load-changed", reinterpret_cast<GCallback>(on_load_changed), this);
    horeyeus_signal_connect(tab->web_view, "load-failed", reinterpret_cast<GCallback>(on_load_failed), this);
    horeyeus_signal_connect(tab->web_view, "notify::title", reinterpret_cast<GCallback>(on_title_notify), this);
    horeyeus_signal_connect(tab->web_view, "notify::is-playing-audio", reinterpret_cast<GCallback>(+[](GObject* obj, void*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        for (const auto& t : app->tabs_)
            if (reinterpret_cast<GObject*>(t->web_view) == obj) { app->update_tab_audio(t.get()); return; }
    }), this);
    if (tab->muted) webkit_web_view_set_is_muted(tab->web_view, 1);  // a rebuilt view starts unmuted
    update_tab_audio(tab);
    horeyeus_signal_connect(tab->web_view, "notify::favicon", reinterpret_cast<GCallback>(+[](GObject* obj, void*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        for (const auto& t : app->tabs_) {
            if (reinterpret_cast<GObject*>(t->web_view) == obj) {
                if (!tab_extra(t->web_view).sleeping) app->update_tab_icon(t.get());  // an unloaded tab keeps its icon
                break;
            }
        }
    }), this);
    update_tab_icon(tab, true);  // a new view: nothing of the old page (or old container) stays
    // Same-document moves (pushState, #hash links) fire no load-changed, so Back stayed greyed out on them.
    horeyeus_signal_connect(tab->web_view, "notify::uri", reinterpret_cast<GCallback>(+[](GObject* obj, void*, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        if (app->current_tab_ && reinterpret_cast<GObject*>(app->current_tab_->web_view) == obj) app->update_nav_buttons();
    }), this);
    horeyeus_signal_connect(tab->web_view, "notify::estimated-load-progress",
                            reinterpret_cast<GCallback>(on_progress_notify), this);
    refuse_tab_drops(reinterpret_cast<GtkWidget*>(tab->web_view));
    horeyeus_signal_connect(tab->web_view, "decide-policy", reinterpret_cast<GCallback>(on_decide_policy), this);
    attach_mouse_gestures(tab);  // [fix] item 1
    // Web pages: camera, microphone, location and notifications follow the stored site choice or ask on a bar. Connected
    // first; it returns 0 for goudp:// and built-in pages and for every other kind of request, so the old handler still runs.
    horeyeus_signal_connect(tab->web_view, "permission-request", reinterpret_cast<GCallback>(+[](WebKitWebView* view, gpointer request, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load() || !request) return 0;
        const gchar* uri = webkit_web_view_get_uri(view);
        if (!uri || !is_web_uri(uri)) return 0;
        using GType = gsize;
        static const auto is_a = reinterpret_cast<gboolean (*)(gpointer, GType)>(dlsym(RTLD_DEFAULT, "g_type_check_instance_is_a"));
        auto type_of = [](const char* fn) -> GType {
            const auto f = reinterpret_cast<GType (*)()>(dlsym(RTLD_DEFAULT, fn));
            return f ? f() : 0;
        };
        static const GType t_media = type_of("webkit_user_media_permission_request_get_type");
        static const GType t_geo = type_of("webkit_geolocation_permission_request_get_type");
        static const GType t_notif = type_of("webkit_notification_permission_request_get_type");
        if (!is_a) return 0;
        std::vector<std::string> kinds;
        std::string what;
        if (t_media && is_a(request, t_media)) {
            static const auto for_audio = reinterpret_cast<gboolean (*)(gpointer)>(dlsym(RTLD_DEFAULT, "webkit_user_media_permission_is_for_audio_device"));
            static const auto for_video = reinterpret_cast<gboolean (*)(gpointer)>(dlsym(RTLD_DEFAULT, "webkit_user_media_permission_is_for_video_device"));
            const bool audio = for_audio && for_audio(request), video = for_video && for_video(request);
            if (video) kinds.push_back("camera");
            if (audio) kinds.push_back("microphone");
            what = audio && video ? "use your camera and microphone" : video ? "use your camera" : "use your microphone";
        } else if (t_geo && is_a(request, t_geo)) {
            kinds = {"location"};
            what = "use your location";
        } else if (t_notif && is_a(request, t_notif)) {
            kinds = {"notifications"};
            what = "show notifications";
        } else {
            return 0;  // other kinds keep WebKit's default (and the old handler)
        }
        BrowserTab* tab = nullptr;
        for (const auto& t : app->tabs_) if (t->web_view == view) { tab = t.get(); break; }
        const std::string host = SitePrefs::host_of(uri);
        const bool tor = tab && (tab->tor_enabled || app->config_.tor_whole_browser);
        if (!tab || tab->udp || tor || host.empty() || kinds.empty()) { perm_call("webkit_permission_request_deny", request); return 1; }
        const bool store = !tab->isolated;  // an isolated tab asks every time and remembers nothing
        bool any_block = false, all_allow = store;
        if (store) {
            for (const auto& k : kinds) {
                const Perm p = g_site_prefs.permission(host, k);
                if (p == Perm::Block) any_block = true;
                if (p != Perm::Allow) all_allow = false;
            }
        }
        // "Never ask me for this": refused before the question bar; the message comes once per site and kind.
        std::vector<Perm> answers;
        for (const auto& k : kinds) answers.push_back(store ? g_site_prefs.permission(host, k) : Perm::Ask);
        if (permission_defaults::refuse(kinds, answers, app->config_.permission_defaults)) {
            bool first_time = false;
            for (const auto& k : kinds) first_time = g_perm_default_named.insert({host, k}).second || first_time;
            if (first_time)
                app->show_status_toast_action(permission_defaults::notice_text(tab->isolated ? std::string() : host, what), "Change",
                                              [app]() { app->open_tab("perow://settings/?tab=privacy#site-asks", true); }, 7000);
            perm_call("webkit_permission_request_deny", request);
            return 1;
        }
        if (any_block) { perm_call("webkit_permission_request_deny", request); return 1; }
        if (all_allow) { perm_call("webkit_permission_request_allow", request); return 1; }
        if (g_perm_queue.size() >= 6) { perm_call("webkit_permission_request_deny", request); return 1; }
        perm_ensure_bar(app->root_box_, app->site_bar_);
        g_object_ref(request);
        g_perm_queue.push_back({request, view, host, kinds, what, store});
        if (g_perm_queue.size() == 1) perm_show_front();
        return 1;
    }), this);
    horeyeus_signal_connect(tab->web_view, "permission-request", reinterpret_cast<GCallback>(on_goudp_permission_request), nullptr);
    // A page that was allowed to notify: the text is shown as a toast (plain text, cut short).
    horeyeus_signal_connect(tab->web_view, "show-notification", reinterpret_cast<GCallback>(+[](WebKitWebView* view, gpointer notification, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load() || !notification) return 1;
        const auto title_fn = reinterpret_cast<const gchar* (*)(gpointer)>(dlsym(RTLD_DEFAULT, "webkit_notification_get_title"));
        const auto body_fn = reinterpret_cast<const gchar* (*)(gpointer)>(dlsym(RTLD_DEFAULT, "webkit_notification_get_body"));
        const gchar* uri = webkit_web_view_get_uri(view);
        const std::string host = uri ? SitePrefs::host_of(uri) : std::string();
        // [fix3] 3: allowed = the stored site choice OR an Allow click for this page (not remembered, or an isolated tab).
        if (host.empty() || (g_site_prefs.permission(host, "notifications") != Perm::Allow &&
                             !g_notif_session_allow.count({view, host}))) return 1;
        // [save] A66: a desktop notification for a site set to Allow (title cut at 80, body at 200 characters, plain text, only the
        // host, no links). A click presents the window and selects the tab. Isolated and Tor tabs get the toast only; so does
        // everything when the notification service is not there.
        const std::string ntitle = title_fn && title_fn(notification) ? title_fn(notification) : "";
        const std::string nbody = body_fn && body_fn(notification) ? body_fn(notification) : "";
        BrowserTab* ntab = nullptr;
        for (const auto& t : app->tabs_) if (t->web_view == view) { ntab = t.get(); break; }
        auto toast = [app, line = notification_line(host, ntitle, nbody)]() {
            app->show_status_toast(line, 7000);
            notice_window_if_unfocused(app->window_);
        };
        if (!ntab || ntab->isolated || ntab->tor_enabled || app->config_.tor_whole_browser) { toast(); return 1; }
        desktop_notify(web_notice_text(host, ntitle, nbody),
                       [app, ntab, view]() {
                           if (!app->tab_alive(ntab) || ntab->web_view != view) return;
                           app->select_tab(ntab);
                           gtk_window_present(reinterpret_cast<GtkWindow*>(app->window_));
                       },
                       toast);
        return 1;
    }), this);
    // [life] A44: our entries are added to the end of WebKit's own page menu (the defaults stay).
    horeyeus_signal_connect(tab->web_view, "context-menu", reinterpret_cast<GCallback>(+[](WebKitWebView* view, WebKitContextMenu* menu, GdkEvent*, WebKitHitTestResult* hit, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
        app->life_extend_context_menu(view, menu, hit);
        return 0;  // WebKit still shows the menu
    }), this);
    horeyeus_signal_connect(tab->web_view, "create", reinterpret_cast<GCallback>(on_create_popup), this);
    // [keys] A31: the address of the hovered link, as plain text (keys link_hover_text), only for the visible tab; never logged or stored
    horeyeus_signal_connect(tab->web_view, "mouse-target-changed", reinterpret_cast<GCallback>(+[](WebKitWebView* v, WebKitHitTestResult* hit, guint, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        if (!g_link_bar || !g_link_lbl) return;
        if (!app->current_tab_ || app->current_tab_->web_view != v) return;
        const gchar* uri = (hit && webkit_hit_test_result_context_is_link(hit)) ? webkit_hit_test_result_get_link_uri(hit) : nullptr;
        const std::string text = uri ? link_hover_text(uri) : std::string();
        if (text.empty()) { gtk_widget_hide(g_link_bar); return; }
        gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_link_lbl), text.c_str());
        gtk_widget_show(g_link_bar);
    }), this);
    // [keys] B61: Ctrl+mouse wheel zooms in 10% steps through adjust_zoom (per-site memory; isolated and Tor tabs never write it)
    horeyeus_signal_connect(tab->web_view, "scroll-event", reinterpret_cast<GCallback>(+[](GtkWidget* w, GdkEvent* ev, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        guint st = 0;
        gdk_event_get_state(ev, &st);
        if (!(st & GDK_CONTROL_MASK) || (st & (GDK_MOD1_MASK | GDK_SHIFT_MASK))) return 0;
        if (!app->current_tab_ || reinterpret_cast<GtkWidget*>(app->current_tab_->web_view) != w) return 0;
        static double acc = 0;
        int steps = 0;
        guint dir = 4;
        gdk_event_get_scroll_direction(ev, &dir);
        if (dir == 0) steps = 1;
        else if (dir == 1) steps = -1;
        else if (dir == 4) {
            double dx = 0, dy = 0;
            gdk_event_get_scroll_deltas(ev, &dx, &dy);
            steps = wheel_zoom_steps(&acc, dy);
        } else return 1;
        if (steps != 0) app->adjust_zoom(0.1 * steps, false);
        return 1;
    }), this);
    horeyeus_signal_connect(tab->web_view, "enter-fullscreen", reinterpret_cast<GCallback>(on_enter_fullscreen), this);
    horeyeus_signal_connect(tab->web_view, "leave-fullscreen", reinterpret_cast<GCallback>(on_leave_fullscreen), this);
    horeyeus_signal_connect(tab->web_view, "web-process-terminated",
                            reinterpret_cast<GCallback>(on_web_process_terminated), this);

    if (tab == current_tab_) {
        gint pg = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                        reinterpret_cast<GtkWidget*>(tab->web_view));
        if (pg >= 0) gtk_notebook_set_current_page(reinterpret_cast<GtkNotebook*>(notebook_), pg);
    }

    // [life] A76: a tab restored from a session starts unloaded (title only) and loads when first selected (select_tab).
    // tab->uri keeps its pending address, so a session written before it ever loaded still holds the real address.
    if (life_lazy_open_ && !was_split && ui_life::starts_unloaded(tab == current_tab_ && !g_restore_defer_shown, tab->tor_enabled, true) && target_url != "perow://tor-blocked/") {
        TabExtra& lx = tab_extra(tab->web_view);
        lx.lazy = true;
        lx.sleeping = true;
        lx.last_active = memory_saver_now();
        tab->title = ui_life::lazy_tab_title(target_url);
        return;
    }
    load_uri_in_tab(tab, target_url);
    if(was_split && tab!=current_tab_)split_with_tab(tab);
}

// ==================== TAB ORDER (tab_order.hpp) ====================
std::vector<tab_order::Ref> BrowserApp::tab_order_refs() const {
    std::vector<tab_order::Ref> strip;
    strip.reserve(tabs_.size());
    for (const auto& t : tabs_)
        strip.push_back({t->tab_id, t->opener_id, t->pinned, t->shown_order, tab_groups_.group_of(t->tab_id).value_or(0)});
    return strip;
}

BrowserTab* BrowserApp::open_link_tab(BrowserTab* from, const std::string& url, bool switch_to, bool isolated, bool tor) {
    link_from_id_ = from ? from->tab_id : 0;  // only the id: open_tab may move tabs_
    return open_tab(url, switch_to, isolated, tor);
}

size_t BrowserApp::link_tab_place(const BrowserTab& tab) {
    const std::vector<tab_order::Ref> strip = tab_order_refs();
    if (const int group = tab_order::group_of(strip, tab.opener_id)) {
        tab_groups_.assign(tab.tab_id, group);
        tab_groups_.set_collapsed(group, false);  // the new tab must be seen
    }
    return tab_order::new_link_slot(strip, tab.opener_id, config_.tab_links_open);
}

// Going to a tab that has nothing to do with the one shown before ends the memory of who opened whom. The split pane
// is on screen too, so a tab of its family keeps the memory.
void BrowserApp::tab_order_shown(BrowserTab* tab) {
    const std::vector<tab_order::Ref> strip = tab_order_refs();
    if (tab_order::leaves_family(strip, shown_id_, tab->tab_id) &&
        (!split_tab_ || tab_order::leaves_family(strip, split_tab_->tab_id, tab->tab_id)))
        for (const auto& t : tabs_) t->opener_id = 0;
    shown_id_ = tab->tab_id;
    tab->shown_order = ++shown_count_;
}

// ==================== TAB OPEN, CLOSE AND SELECT ====================
BrowserTab* BrowserApp::open_tab(const std::string& url,
                                 bool switch_to,
                                 bool force_isolated,
                                 bool force_tor) {
    auto tab = std::make_unique<BrowserTab>();
    tab->tab_id = next_tab_id_++;  // [tabs] A55
    tab->zoom_level = config_.default_zoom;
    tab->uri = url.empty() ? "perow://home/" : migrate_legacy_scheme(url);

    bool want_tor = force_tor;
    if (want_tor) {
        TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (st.running) {
            active_tor_proxy_uri_ = st.proxy_uri;
        } else {
            tab->pending_tor_url = normalize_browser_input(tab->uri, config_);
            tab->uri = "perow://tor-blocked/";
            show_status_toast(st.message, 9000);
        }
    }
    bool want_iso = force_isolated || config_.isolate_tabs || config_.tor_whole_browser || want_tor;

    tab->tab_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_box), "tab-item");
    // tab_box (the strip child: drag, reorder, CSS) > revealer (new-tab slide-in) > row with dot, title, close.
    GtkWidget* tab_reveal = gtk_revealer_new();
    GtkWidget* tab_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    tab->tab_row = tab_row;
    gtk_container_add(reinterpret_cast<GtkContainer*>(tab_reveal), tab_row);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab->tab_box), tab_reveal, 1, 1, 0);
    // Status dot (isolated / Tor / split); coloured by the tab-iso / tab-tor / tab-split classes in CSS.
    GtkWidget* tab_dot = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(tab_dot), "tab-dot");
    gtk_widget_set_valign(tab_dot, GTK_ALIGN_CENTER);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), tab_dot, 0, 0, 0);
    tab->tab_btn = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_btn), "tab-btn");
    tab->tab_label = gtk_label_new("New Tab");
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(tab->tab_label), 3);
    size_tab_label(tab.get());
    const bool vertical_tabs = config_.beta.get(beta::kTabPosition) == "left";
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(tab->tab_label), 0.0f);
    // Icon and title are both inside the button, so click, drag and right-click work on the icon too.
    tab->tab_title_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    tab->tab_icon = gtk_image_new();
    tab->tab_icon_fallback = gtk_icons::make("globe", false, 16);
    for (GtkWidget* icon : {tab->tab_icon, tab->tab_icon_fallback}) {
        gtk_style_context_add_class(gtk_widget_get_style_context(icon), "tab-icon");
        gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
        gtk_widget_set_no_show_all(icon, 1);  // update_tab_icon() shows one of the two
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab->tab_title_box), icon, 0, 0, 0);
    }
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab->tab_title_box), tab->tab_label, 1, 1, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(tab->tab_btn), tab->tab_title_box);

    tab->mute_btn = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->mute_btn), "tab-mute");
    tab->mute_icon = gtk_icons::make("volume-2", false, 18);
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->mute_icon), "icon-sm");
    gtk_container_add(reinterpret_cast<GtkContainer*>(tab->mute_btn), tab->mute_icon);
    gtk_widget_show(tab->mute_icon);
    gtk_widget_set_no_show_all(tab->mute_btn, 1);  // update_tab_audio() shows it

    tab->close_btn = gtk_button_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->close_btn), "tab-close");
    {
        GtkWidget* cx = gtk_icons::make("x", false, 18);
        gtk_style_context_add_class(gtk_widget_get_style_context(cx), "icon-sm");
        gtk_container_add(reinterpret_cast<GtkContainer*>(tab->close_btn), cx);
    }
    gtk_widget_set_tooltip_text(tab->close_btn, "Close tab");
    // Pin marker for a pinned tab in the side strip; shown by fit_tabs_to_window().
    tab->pin_icon = gtk_icons::make("pin", false, 18);
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->pin_icon), "tab-pin");
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->pin_icon), "icon-sm");
    gtk_widget_set_valign(tab->pin_icon, GTK_ALIGN_CENTER);
    gtk_widget_set_no_show_all(tab->pin_icon, 1);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), tab->tab_btn, 1, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), tab->pin_icon, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), tab->mute_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_row), tab->close_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_strip_), tab->tab_box, 0, 0, 0);
    // New tabs open in one motion: the revealer grows from zero to the final width (fit_tabs_to_window) over 180ms
    // while .tab-new fades the opacity in over the same 180ms. Tabs restored at startup and reduced motion
    // show at once (the revealer also skips its animation when gtk-enable-animations is off).
    const bool animate_in = ui_ready_ && animations_enabled();
    auto* rv = reinterpret_cast<GtkRevealer*>(tab_reveal);
    gtk_revealer_set_transition_type(rv, !animate_in ? GTK_REVEALER_TRANSITION_TYPE_NONE
                                         : vertical_tabs ? GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN
                                                         : GTK_REVEALER_TRANSITION_TYPE_SLIDE_RIGHT);
    gtk_revealer_set_transition_duration(rv, animate_in ? 180 : 0);
    gtk_revealer_set_reveal_child(rv, animate_in ? 0 : 1);
    if (animate_in) gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_box), "tab-new");
    gtk_widget_show_all(tab->tab_box);
    if (animate_in) {
        struct RevealIn { GtkWidget* box; GtkWidget* reveal; };
        g_object_ref(tab->tab_box);
        g_object_ref(tab_reveal);
        g_idle_add(+[](gpointer d) -> gboolean {  // after the first layout at zero width: slide and fade together
            auto* r = static_cast<RevealIn*>(d);
            gtk_revealer_set_reveal_child(reinterpret_cast<GtkRevealer*>(r->reveal), 1);
            gtk_style_context_remove_class(gtk_widget_get_style_context(r->box), "tab-new");
            g_object_unref(r->reveal);
            g_object_unref(r->box);
            delete r;
            return 0;
        }, new RevealIn{tab->tab_box, tab_reveal});
    }

    BrowserTab* raw = tab.get();
    // Beta "next to current": insert right after the active tab in tabs_ and in tab_strip_ so
    // switching, closing, Ctrl+Tab and Ctrl+1..9 keep following the visible order.
    size_t insert_at = tabs_.size();
    tab->opener_id = std::exchange(link_from_id_, 0);  // [tabs] set by open_link_tab only
    if (tab->opener_id) {
        insert_at = link_tab_place(*tab);  // [tabs] a tab opened from a page: "Links open", not "New tabs open"
    } else if (ui_ready_ && current_tab_ && config_.beta.get(beta::kNewTabOpens) == "next") {
        for (size_t i = 0; i < tabs_.size(); ++i) {
            if (tabs_[i].get() == current_tab_) { insert_at = i + 1; break; }
        }
    }
    insert_at = chrome::new_tab_slot(pinned_flags(), insert_at);  // new tabs open after the pinned group
    if (insert_at < tabs_.size()) {
        tabs_.insert(tabs_.begin() + static_cast<std::ptrdiff_t>(insert_at), std::move(tab));
        gtk_box_reorder_child(reinterpret_cast<GtkBox*>(tab_strip_), raw->tab_box, static_cast<gint>(insert_at));
    } else {
        tabs_.push_back(std::move(tab));
    }

    struct TabCbData { BrowserApp* app; BrowserTab* tab; };
    auto* sel = new TabCbData{this, raw};
    struct TabClick { BrowserApp* app; BrowserTab* tab; };
    g_signal_connect_data(raw->tab_btn, "button-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        auto* tc = static_cast<TabClick*>(d);
        guint button = 0;
        gdk_event_get_button(ev, &button);
        if (!tc->app->tab_alive(tc->tab)) return 0;
        tc->app->hover_card_hide();  // [tabs] A75
        if (button == 1) { tc->app->tab_drag_press(tc->tab, ev); return 0; }  // the button still sees the press
        if (button == 2) {  // middle click closes; deferred, because closing destroys the button handling this event
            struct Close { BrowserApp* app; BrowserTab* tab; std::shared_ptr<std::atomic<bool>> alive; };
            g_idle_add(+[](gpointer p) -> gboolean {
                std::unique_ptr<Close> c(static_cast<Close*>(p));
                // A pinned tab ignores a middle click: it is too easy to hit by accident.
                if (c->alive && c->alive->load() && c->app->tab_alive(c->tab) && !c->tab->pinned) c->app->close_tab(c->tab);
                return 0;
            }, new Close{tc->app, tc->tab, app_alive_flag()});
            return 1;
        }
        if (button != 3) return 0;
        tc->app->show_tab_menu(tc->tab, ev);
        return 1;
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    // [tabs] B51: hovering a tab shows its full title and address as plain text (never markup).
    g_signal_connect_data(raw->tab_btn, "query-tooltip", reinterpret_cast<GCallback>(+[](GtkWidget*, gint, gint, gboolean, GtkTooltip* tip, gpointer d) -> gboolean {
        auto* tc = static_cast<TabClick*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load() || !tc->app->tab_alive(tc->tab)) return 0;
        if (animations_enabled()) return 0;  // [tabs] A75: the hover card replaces this tooltip (with animations off it stays)
        const BrowserTab* t = tc->tab;
        const std::string text = ui_gaps::tab_tooltip_dash(!t->custom_title.empty() ? t->custom_title : t->title, t->uri);  // [gaps] B51: "title - address"
        if (text.empty()) return 0;
        gtk_tooltip_set_text(tip, text.c_str());
        return 1;
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    gtk_widget_set_has_tooltip(raw->tab_btn, 1);
    // [tabs] A75: 600 ms over a tab shows the hover card; leaving the tab (or pressing it) hides it.
    gtk_widget_add_events(raw->tab_btn, GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect_data(raw->tab_btn, "enter-notify-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent*, gpointer d) -> gboolean {
        auto* tc = static_cast<TabClick*>(d);
        if (app_alive_flag() && app_alive_flag()->load() && tc->app->tab_alive(tc->tab)) tc->app->hover_card_arm(tc->tab);
        return 0;
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    g_signal_connect_data(raw->tab_btn, "leave-notify-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent*, gpointer d) -> gboolean {
        auto* tc = static_cast<TabClick*>(d);
        if (app_alive_flag() && app_alive_flag()->load()) tc->app->hover_card_hide();
        return 0;
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    // Drag to reorder / pull out: motion and release come to the button through its implicit pointer grab.
    gtk_widget_add_events(raw->tab_btn, GDK_BUTTON1_MOTION_MASK);
    g_signal_connect_data(raw->tab_btn, "motion-notify-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        auto* tc = static_cast<TabClick*>(d);
        if (!tc->app->tab_alive(tc->tab)) return 0;
        return tc->app->tab_drag_motion(tc->tab, ev);
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    g_signal_connect_data(raw->tab_btn, "button-release-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        auto* tc = static_cast<TabClick*>(d);
        guint button = 0;
        gdk_event_get_button(ev, &button);
        if (button != 1 || !tc->app->tab_alive(tc->tab)) return 0;
        tc->app->tab_drag_release(tc->tab, ev);
        return 0;  // the button must still see the release so it leaves its pressed state
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    // Source side of the hand-over to another window (the drag itself starts in tab_drag_handover).
    g_signal_connect_data(raw->tab_btn, "drag-data-get", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkDragContext*, GtkSelectionData* sel, guint, guint, gpointer d) {
        auto* tc = static_cast<TabClick*>(d);
        if (tc->app->tab_alive(tc->tab)) tc->app->tab_dnd_source_data(tc->tab, sel);
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    g_signal_connect_data(raw->tab_btn, "drag-data-delete", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkDragContext*, gpointer) {
        // The other window took the tab. The tab is closed from "drag-end" (a drop with no failure), not from here.
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    g_signal_connect_data(raw->tab_btn, "drag-failed", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkDragContext*, gint result, gpointer d) -> gboolean {
        auto* tc = static_cast<TabClick*>(d);
        return tc->app->tab_alive(tc->tab) ? tc->app->tab_dnd_source_failed(tc->tab, result) : 0;
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    g_signal_connect_data(raw->tab_btn, "drag-end", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkDragContext*, gpointer d) {
        auto* tc = static_cast<TabClick*>(d);
        if (tc->app->tab_alive(tc->tab)) tc->app->tab_dnd_source_end(tc->tab);
    }), new TabClick{this, raw}, +[](gpointer d, void*) { delete static_cast<TabClick*>(d); }, 0);
    g_signal_connect_data(raw->tab_btn, "clicked",
                          reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                              auto* td = static_cast<TabCbData*>(d);
                              if (td->app->tab_drag_.suppress_click) {  // the release that ends a drag is not a click
                                  td->app->tab_drag_.suppress_click = false;
                                  return;
                              }
                              td->app->select_tab(td->tab);
                          }),
                          sel, +[](gpointer d, void*) { delete static_cast<TabCbData*>(d); }, 0);
    g_signal_connect_data(raw->mute_btn, "clicked",
                          reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                              auto* td = static_cast<TabCbData*>(d);
                              td->app->toggle_mute_tab(td->tab);
                          }),
                          new TabCbData{this, raw}, +[](gpointer d, void*) { delete static_cast<TabCbData*>(d); }, 0);
    auto* cls = new TabCbData{this, raw};
    g_signal_connect_data(raw->close_btn, "clicked",
                          reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                              auto* td = static_cast<TabCbData*>(d);
                              if (!td->tab->pinned) td->app->close_tab(td->tab);
                          }),
                          cls, +[](gpointer d, void*) { delete static_cast<TabCbData*>(d); }, 0);

    if (switch_to || !current_tab_) current_tab_ = raw;
    rebuild_tab_webview(raw, want_iso, want_tor);
    update_tab_label(raw);
    if (switch_to || (current_tab_ == raw && !g_restore_defer_shown)) select_tab(raw);  // [fix3] 4
    else update_tab_styles();
    return raw;
}

// Reload a tab whose page process crashed or ran out of memory, at most once a minute.
void BrowserApp::on_web_process_terminated(WebKitWebView* view, gint, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    for (const auto& t : app->tabs_) {
        if (t->web_view != view) continue;
        const auto now = std::chrono::steady_clock::now();
        const bool again = t->last_crash.time_since_epoch().count() != 0 && now - t->last_crash < std::chrono::minutes(1);
        t->last_crash = now;
        if (again) {
            app->show_status_toast("This page keeps crashing. Press reload to try again.", 8000);
        } else {
            app->show_status_toast("This page crashed and is being reloaded.", 5000);
            app->go_step_view_ = view;
            webkit_web_view_reload(view);
        }
        return;
    }
}

// The question before running downloads are stopped by closing the window, however it is closed. True without asking
// when none is running. False also when the question is already open or the window went away meanwhile.
bool BrowserApp::may_stop_downloads() {
    static bool asking = false;
    if (asking) return false;
    const auto running = close_guard::running(downloads_, g_download_private);
    if (!close_guard::must_ask(running)) return true;
    const auto alive = app_alive_flag();
    asking = true;
    const bool closing = close_anyway(window_, close_guard::heading(running), close_guard::detail(running));
    asking = false;
    return closing && alive && alive->load();
}

void BrowserApp::close_tab(BrowserTab* tab) {
    if (!tab) return;
    // Closing the only tab closes the window, and that stops the downloads. The tab can be gone after the question.
    if (tabs_.size() == 1 && tabs_.front().get() == tab && (!may_stop_downloads() || !tab_alive(tab))) return;
    if (tab_drag_.tab == tab) tab_drag_end(false);
    if (tab_dnd_.tab == tab) tab_dnd_reset();
    if (hover_tab_ == tab) hover_card_hide();  // [tabs] A75
    tab_slide_clear(tab);  // drops the slide offset (provider + reference) before the tab box goes away
    if (is_html_fullscreen_ && tab->web_view == fullscreen_view_) leave_media_fullscreen(false);
    if (split_tab_ && (tab == split_tab_ || tab == current_tab_)) close_split_screen();
    auto it = std::find_if(tabs_.begin(), tabs_.end(),
                           [tab](const std::unique_ptr<BrowserTab>& p) { return p.get() == tab; });
    if (it == tabs_.end()) return;
    size_t idx = static_cast<size_t>(std::distance(tabs_.begin(), it));
    if (closed_tab_storable(tab->uri, tab->isolated, tab->tor_enabled || config_.tor_whole_browser)) {
        g_closed_tabs.push({tab->uri, tab->title == "New Tab" ? std::string() : tab->title, tab->pinned, static_cast<int>(idx),
                            static_cast<int64_t>(std::time(nullptr))});
        closed_tabs_save();
    }
    go_udp_stop(tab->udp, tab->isolated);
    tab->udp.reset();
    if (tab->web_view && passkeys_) passkeys_->forget_view(tab->web_view);
    if (tab->web_view) {
        gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                          reinterpret_cast<GtkWidget*>(tab->web_view));
        if (page >= 0) gtk_notebook_remove_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    }
    release_tab_context(tab);
    gtk_widget_destroy(tab->tab_box);
    if (last_web_tab_ == tab) last_web_tab_ = nullptr;
    const bool was_current = (current_tab_ == tab);
    if (was_current) current_tab_ = nullptr;  // select_tab() must not touch the freed tab
    tab_groups_.unassign(tab->tab_id);  // [tabs] A55: a group with no tab left goes away
    const uint64_t opener = tab->opener_id;  // [tabs] read before the tab is gone
    tabs_.erase(it);

    if (tabs_.empty()) {
        gtk_widget_destroy(window_);
        return;
    }
    if (was_current) {
        select_tab(tabs_[tab_order::after_close(tab_order_refs(), idx, opener, config_.tab_after_close)].get());
    } else {
        update_tab_styles();
    }
}

// [gaps] A77: one modal question with a Cancel button (default) and one action button, the pattern of "Forget this site".
// true = the user pressed the action button. Plain label text (no markup).
static bool gaps_confirm(GtkWidget* window, const char* title, const std::string& text, const char* action) {
    static bool asking = false;
    if (asking || !window) return false;
    asking = true;
    GtkWidget* dlg = gtk_dialog_new();
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(dlg), title);
    gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(dlg), reinterpret_cast<GtkWindow*>(window));
    gtk_window_set_modal(reinterpret_cast<GtkWindow*>(dlg), 1);
    gtk_window_set_resizable(reinterpret_cast<GtkWindow*>(dlg), 0);
    GtkWidget* box = gtk_dialog_get_content_area(reinterpret_cast<GtkDialog*>(dlg));
    GtkWidget* lbl = gtk_label_new(text.c_str());
    gtk_label_set_line_wrap(reinterpret_cast<GtkLabel*>(lbl), 1);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), lbl, 0, 0, 12);
    gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), "Cancel", 1);
    gtk_dialog_add_button(reinterpret_cast<GtkDialog*>(dlg), action, 2);
    gtk_dialog_set_default_response(reinterpret_cast<GtkDialog*>(dlg), 1);
    gtk_widget_show_all(box);
    const gint answer = gtk_dialog_run(reinterpret_cast<GtkDialog*>(dlg));
    gtk_widget_destroy(dlg);
    asking = false;
    return answer == 2;
}

// [life] A77: "Unload tab" in the tab menu. Same rules and the same unload as the memory saver (memory_saver_put_to_sleep):
// never private, loading or split tabs, nor a page with typed-in text; a pinned or audio-playing tab only after a question [gaps]; the current tab only when
// another tab can be shown first.
void BrowserApp::unload_tab(BrowserTab* tab) {
    if (!tab || !tab->web_view) return;
    // [gaps] A77: `asked` = the user confirmed unloading a pinned tab or one that plays sound (those two rules are then waived)
    auto facts_for = [this](BrowserTab* t, bool asked) {
        ui_life::UnloadFacts f;
        f.web_page = is_web_uri(t->uri);
        f.private_tab = t->isolated || t->tor_enabled || t->udp || config_.tor_whole_browser;
        f.pinned = t->pinned && !asked;
        f.playing_audio = webkit_web_view_is_playing_audio(t->web_view) != 0 && !asked;
        f.loading = webkit_web_view_is_loading(t->web_view) != 0;
        f.already_unloaded = tab_extra(t->web_view).sleeping;
        f.split_pane = t == split_tab_;
        f.current = t == current_tab_;
        f.tab_count = tabs_.size();
        return f;
    };
    bool asked = false;
    ui_life::UnloadVerdict v = ui_life::unload_verdict(facts_for(tab, false));
    if (v == ui_life::UnloadVerdict::Pinned || v == ui_life::UnloadVerdict::PlayingAudio) {
        // [gaps] A77: a pinned tab or one that plays sound is not refused: the user is asked first (the same modal dialog as
        // "Forget this site"); the other rules (private, loading, split pane, only tab, unsaved input) still apply.
        const std::string ask = ui_gaps::unload_ask_text(tab->pinned, webkit_web_view_is_playing_audio(tab->web_view) != 0);
        if (!gaps_confirm(window_, "Unload tab", ask, "Unload tab") || !tab_alive(tab) || !tab->web_view) return;
        asked = true;
        v = ui_life::unload_verdict(facts_for(tab, true));
    }
    if (v != ui_life::UnloadVerdict::Ok) { show_status_toast(ui_life::unload_refusal_text(v), 4000); return; }
    eval_js_bool(tab->web_view, memory_saver_unsaved_js(), [this, facts_for, asked](WebKitWebView* view, bool unsaved) {
        BrowserTab* t = nullptr;
        for (const auto& x : tabs_) if (x->web_view == view) { t = x.get(); break; }
        if (!t) return;
        if (unsaved) { show_status_toast(ui_life::unsaved_input_refusal_text(), 5000); return; }
        const ui_life::UnloadVerdict again = ui_life::unload_verdict(facts_for(t, asked));  // the page may have changed meanwhile
        if (again != ui_life::UnloadVerdict::Ok) { show_status_toast(ui_life::unload_refusal_text(again), 4000); return; }
        if (t == current_tab_) {
            std::vector<bool> sleeping;
            size_t at = 0;
            for (size_t i = 0; i < tabs_.size(); ++i) {
                if (tabs_[i].get() == t) at = i;
                sleeping.push_back(tabs_[i]->web_view && tab_extra(tabs_[i]->web_view).sleeping);
            }
            const int next = ui_life::neighbour_to_select(at, sleeping);
            if (next < 0) { show_status_toast(ui_life::unload_refusal_text(ui_life::UnloadVerdict::OnlyTab), 4000); return; }
            select_tab(tabs_[static_cast<size_t>(next)].get());
            if (t == current_tab_) return;  // the other tab could not be shown: keep this one
        }
        memory_saver_put_to_sleep(t);
        update_tab_styles();
        show_status_toast("Tab unloaded. It loads again when you select it.", 3000);
    });
}

// [life] B92: crash recovery. While a window process runs it keeps <data_root>/running-<pid>.lock (owner-only): the process id and
// start time, and the addresses (http, https) of its ordinary tabs; nothing about isolated, Tor or goudp:// tabs, and nothing at all
// with Tor for the whole browser. A clean exit removes it. A lock whose process is gone marks a crash: the next start reads it,
// deletes it at once, and offers to reopen those tabs. The file is the only thing written, with restore_tabs on or off.
namespace {
long long life_proc_start(long long pid) {
    std::ifstream in("/proc/" + std::to_string(pid) + "/stat", std::ios::binary);
    if (!in) return -1;
    std::string line;
    std::getline(in, line);
    return ui_life::parse_proc_start_time(line);
}
bool life_pid_exists(long long pid) {
    std::error_code ec;
    if (fs::exists("/proc/" + std::to_string(pid), ec)) return true;
    return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
}
}  // namespace

void BrowserApp::life_recovery_write(bool force) {
    if (life_lock_path_.empty() || config_.tor_whole_browser) return;
    std::vector<ui_life::RecoveryTab> tabs;
    for (const auto& t : tabs_) {
        if (t->isolated || t->tor_enabled || t->udp) continue;
        tabs.push_back({life_session_address(t.get()), t->pinned});
    }
    const long long pid = static_cast<long long>(::getpid());
    const std::string text = ui_life::serialize_recovery_lock(pid, life_proc_start(pid), tabs);
    if (!force && text == life_lock_last_) return;
    std::error_code ec;
    fs::create_directories(fs::path(life_lock_path_).parent_path(), ec);
    const std::string tmp = life_lock_path_ + ".tmp";
    if (write_private_file(tmp, text)) {
        fs::rename(tmp, life_lock_path_, ec);
        if (!ec) life_lock_last_ = text;
        else fs::remove(tmp, ec);
    }
}

void BrowserApp::life_recovery_end() {
    if (life_lock_path_.empty()) return;
    std::error_code ec;
    fs::remove(life_lock_path_, ec);
    fs::remove(life_lock_path_ + ".tmp", ec);
    life_lock_path_.clear();
}

void BrowserApp::life_recovery_start() {
    const std::string root = UserConfig::data_root_dir();
    const long long me = static_cast<long long>(::getpid());
    std::vector<ui_life::RecoveryTab> found;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const long long pid = ui_life::recovery_lock_pid(it->path().filename().string());
        if (pid <= 0 || pid == me) continue;
        std::error_code e2;
        if (!fs::is_regular_file(fs::symlink_status(it->path(), e2)) || e2 || fs::file_size(it->path(), e2) > (1u << 20)) continue;
        std::ifstream in(it->path(), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        const ui_life::RecoveryLock lock = ui_life::parse_recovery_lock(text);
        if (lock.valid && ui_life::lock_owner_alive(life_pid_exists(pid), lock.start, life_proc_start(pid))) continue;  // another window runs
        found.insert(found.end(), lock.tabs.begin(), lock.tabs.end());
        fs::remove(it->path(), e2);  // read once: whatever the answer, the addresses leave the disk now
    }
    if (!config_.tor_whole_browser) life_lock_path_ = (fs::path(root) / ui_life::recovery_lock_name(me)).string();
    life_recovery_write(true);
    std::vector<std::string> open_urls;
    for (const auto& t : tabs_) open_urls.push_back(t->uri);
    const std::vector<ui_life::RecoveryTab> offer = ui_life::recovery_to_offer(found, open_urls);
    if (offer.empty()) return;
    ask_bar_show(root_box_, site_bar_, ui_life::recovery_offer_text(offer.size()), "Restore", [this, offer]() {
        life_lazy_open_ = true;  // the first tab loads, the others when first selected
        bool first = true;
        for (const auto& t : offer) {
            BrowserTab* nt = open_tab(t.url, first);
            if (nt && t.pinned) set_tab_pinned(nt, true, false);
            first = false;
        }
        life_lazy_open_ = false;
        show_status_toast("Restored " + std::to_string(offer.size()) + (offer.size() == 1 ? " tab" : " tabs"), 4000);
    });
}

void BrowserApp::reopen_closed_tab() {
    std::optional<ClosedTab> ct = g_closed_tabs.pop();
    if (!ct) {
        show_status_toast("No recently closed tabs");  // [tabs] B81
        return;
    }
    closed_tabs_save();
    BrowserTab* t = open_tab(ct->url, true);
    if (t) {
        if (ct->pinned) set_tab_pinned(t, true, false);
        else if (ct->index >= 0 && static_cast<size_t>(ct->index) < tabs_.size()) tab_move_to_index(t, static_cast<size_t>(ct->index), false);
    }
    show_status_toast("REOPENED TAB: " + ct->url);
}

void BrowserApp::update_tab_label(BrowserTab* tab) {
    if (!tab || !tab->tab_label) return;
    std::string prefix;
    if (tab->tor_enabled || config_.tor_whole_browser) prefix += "[TOR] ";
    else if (tab->isolated) prefix += "[ISO] ";
    std::string base = !tab->custom_title.empty() ? tab->custom_title : (tab->title.empty() ? "New Tab" : tab->title);
    if (config_.beta.get(beta::kTabStyle) == "bracket") base = ascii_upper(base);
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(tab->tab_label), (prefix + base).c_str());
    // [tabs] B51: the tooltip (full title and address, plain text) is built by the tab button's query-tooltip handler,
    // so it is always current; a pinned tab shows only its icon in a horizontal strip, so the title lives there.
    if (tab->tab_btn) gtk_widget_set_has_tooltip(tab->tab_btn, 1);
}

// Speaker button: shown while the tab plays audio, and on a muted tab so it can be unmuted there.
void BrowserApp::update_tab_audio(BrowserTab* tab) {
    if (!tab || !tab->mute_btn) return;
    const bool playing = tab->web_view && webkit_web_view_is_playing_audio(tab->web_view);
    gtk_icons::set(tab->mute_icon, tab->muted ? "volume-x" : "volume-2");
    gtk_widget_set_tooltip_text(tab->mute_btn, tab->muted ? "Unmute tab" : "Mute tab");
    if (playing || tab->muted) gtk_widget_show(tab->mute_btn);
    else gtk_widget_hide(tab->mute_btn);
    fit_tabs_to_window();  // the button changes how much room the tab needs
}

// Shows the page's icon in the tab, or the globe when it has none. While a site loads its next page the old icon
// stays, so it does not flicker; `reset` drops it at once.
void BrowserApp::update_tab_icon(BrowserTab* tab, bool reset) {
    if (!tab || !tab->tab_icon || !tab->tab_icon_fallback) return;
    const std::string host = PrivacyManager::extract_site_host(tab->uri);
    auto* image = reinterpret_cast<GtkImage*>(tab->tab_icon);
    // The surface belongs to WebKit: never destroy it.
    cairo_surface_t* src = !reset && tab->web_view ? webkit_web_view_get_favicon(tab->web_view) : nullptr;
    const int w = src ? cairo_image_surface_get_width(src) : 0, h = src ? cairo_image_surface_get_height(src) : 0;
    if (w > 0 && h > 0) {
        const int factor = std::max(1, static_cast<int>(gtk_widget_get_scale_factor(tab->tab_icon)));
        const int side = static_cast<int>(std::lround(16 * std::clamp(config_.ui_scale, 0.75, 2.0))) * factor;
        const double k = static_cast<double>(side) / std::max(w, h);
        cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, side, side);
        cairo_t* cr = cairo_create(out);
        cairo_translate(cr, (side - w * k) / 2.0, (side - h * k) / 2.0);
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, src, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_destroy(cr);
        cairo_surface_set_device_scale(out, factor, factor);
        gtk_image_set_from_surface(image, out);  // keeps its own reference
        cairo_surface_destroy(out);
        tab->icon_host = host;
    } else if (reset || tab->icon_host.empty() || tab->icon_host != host) {
        gtk_image_clear(image);
        tab->icon_host.clear();
    }
    const bool has_icon = !tab->icon_host.empty();
    gtk_widget_set_visible(tab->tab_icon, has_icon);
    gtk_widget_set_visible(tab->tab_icon_fallback, !has_icon);
    if (!reset && has_icon) save_bookmark_icon(tab);
}

void BrowserApp::select_tab(BrowserTab* tab) {
    if (!tab) return;
    if (is_html_fullscreen_ && tab->web_view != fullscreen_view_) leave_media_fullscreen(true);
    if (tab == split_tab_) { swap_split_tabs(); return; }
    if (current_tab_ && current_tab_ != tab) capture_tab_thumb(current_tab_);  // preview for the tab switcher
    // Memory saver: the tab being left starts its idle time now; an unloaded tab comes back when it is selected.
    if (current_tab_ && current_tab_ != tab && current_tab_->web_view) tab_extra(current_tab_->web_view).last_active = memory_saver_now();
    current_tab_ = tab;
    tab_order_shown(tab);  // [tabs] tab_order.hpp
    if (tab->web_view && tab_extra(tab->web_view).lazy) {  // [life] A76: first time shown: load the pending address the normal way
        TabExtra& lx = tab_extra(tab->web_view);
        lx.lazy = false;
        lx.sleeping = false;
        load_uri_in_tab(tab, tab->uri);
    }
    if (tab->web_view) { memory_saver_wake(tab); tab_extra(tab->web_view).last_active = memory_saver_now(); }
    if (is_web_uri(tab->uri)) last_web_tab_ = tab;
    if (passkeys_) passkeys_->on_tab_selected(tab->web_view);
    if (tab->web_view) {
        gint page = gtk_notebook_page_num(reinterpret_cast<GtkNotebook*>(notebook_),
                                          reinterpret_cast<GtkWidget*>(tab->web_view));
        if (page >= 0) gtk_notebook_set_current_page(reinterpret_cast<GtkNotebook*>(notebook_), page);
    }
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(url_entry_), tab->uri.c_str());
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(window_),
                         (tab->title.empty() ? "PEROW" : tab->title + " \xE2\x80\x94 PEROW").c_str());
    update_tab_styles();
    update_nav_buttons();
    update_security_badge();
    update_bookmark_button();
    update_privacy_control_buttons();
    if (config_.bookmarks_bar_mode_effective() == "new_tab_only") apply_bookmarks_bar();  // the bar follows the tab shown
    if (privacy_panel_ && gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
    if (tab->web_view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(tab->web_view));
}

// ==================== TAB DRAG (REORDER AND PULL OUT) ====================
// Press on a tab and move past 8px: the tab follows the pointer along the strip, over its neighbours, and takes the
// slot of any neighbour it covers by half (tabs_ and the strip stay in step). At the ends of an overflowing strip it
// scrolls. Letting go more than 40px off the strip, or outside the window, opens the tab in a new window. Overshooting
// the window sideways (up to kSideOutMarginPx) keeps rearranging. Single clicks are untouched.
// Settings -> tab_drag_mode: "instant" skips the slides, "off" leaves only the pull-out.
bool BrowserApp::tab_slides_on() const { return config_.tab_drag_mode == "animated" && animations_enabled(); }

bool BrowserApp::tab_drag_pointer(BrowserTab* tab, GdkEvent* event, TabPointer& out) const {
    if (!tab || !tab->tab_btn || !tab->tab_box || !tab_strip_ || !window_) return false;
    // Every frame comes from gtk_widget_get_pointer (GTK resolves the pointer against each widget's own allocation),
    // never from the raw event coordinates, which are relative to the event's GdkWindow, not to the tab button.
    if (!gtk_widget_get_realized(tab_strip_) || !gtk_widget_get_realized(tab->tab_box) || !gtk_widget_get_realized(window_))
        return false;
    gint sx = 0, sy = 0, bx = 0, by = 0, wnx = 0, wny = 0, vx = 0, vy = 0;
    gtk_widget_get_pointer(tab_strip_, &sx, &sy);
    gtk_widget_get_pointer(tab->tab_box, &bx, &by);
    gtk_widget_get_pointer(window_, &wnx, &wny);
    gtk_widget_get_pointer(tab_scroll_, &vx, &vy);
    out.vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
    out.along = out.vertical ? sy : sx;
    out.across = out.vertical ? sx : sy;
    out.box_x = bx;
    out.box_y = by;
    out.view = out.vertical ? vy : vx;
    const int win_w = gtk_widget_get_allocated_width(window_), win_h = gtk_widget_get_allocated_height(window_);
    out.outside_window = out.vertical ? tabdrag::left_window(wny, wnx, win_h, win_w) : tabdrag::left_window(wnx, wny, win_w, win_h);
    out.have_root = gdk_event_get_root_coords(event, &out.root_x, &out.root_y) != 0;
    return true;
}

void BrowserApp::tab_drag_press(BrowserTab* tab, GdkEvent* event) {
    if (tab_drag_.tab) tab_drag_end(false);  // a drag that never saw its release
    tab_drag_.suppress_click = false;
    TabPointer p;
    if (!tab_drag_pointer(tab, event, p)) return;
    tab_drag_.tab = tab;
    tab_drag_.pressed = true;
    tab_drag_.active = false;
    tab_drag_.out = false;
    tab_drag_.press_x = p.along;
    tab_drag_.press_y = p.across;
    tab_drag_.off_x = p.box_x;
    tab_drag_.off_y = p.box_y;
    tab_drag_.grab = p.vertical ? p.box_y : p.box_x;
    tab_drag_.starts.clear();
    tab_drag_.sizes.clear();
}

gboolean BrowserApp::tab_drag_motion(BrowserTab* tab, GdkEvent* event) {
    if (!tab_drag_.pressed || tab_drag_.tab != tab) return 0;
    guint state = 0;
    gdk_event_get_state(event, &state);
    if (!(state & GDK_BUTTON1_MASK)) {  // the release got lost (grab broken): give up quietly
        tab_drag_end(false);
        return 0;
    }
    TabPointer p;
    if (!tab_drag_pointer(tab, event, p)) return 0;
    const bool rearrange = config_.tab_drag_mode != "off";
    const int extent = p.vertical ? gtk_widget_get_allocated_width(tab_strip_) : gtk_widget_get_allocated_height(tab_strip_);
    const bool out = p.outside_window || tabdrag::pulled_out(p.across, extent);
    if (!tab_drag_.active) {
        if (!tabdrag::exceeds_threshold(p.along - tab_drag_.press_x, p.across - tab_drag_.press_y)) return 0;
        if (!rearrange && !out) return 0;  // rearranging is off: still a click until the tab is pulled out
        tab_drag_.active = true;
        gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_box), "tab-dragging");
        if (rearrange) tab_drag_begin_visual(tab, p);
    }
    tab_drag_.along = p.along;
    tab_drag_.view = p.view;
    if (rearrange) tab_drag_follow(p.along);
    tab_drag_.out = out;
    // Pointer left the strip: the press becomes a real drag-and-drop that another window can accept (see below).
    // A tab that cannot travel (Tor, or an address other windows may not open) keeps the plain release behaviour.
    if (tab_drag_.out && tab_drag_handover(tab, event)) return 1;
    if (rearrange && !tab_drag_.out) tab_drag_reorder();
    return 1;
}

void BrowserApp::tab_drag_reorder() {
    if (!tab_drag_.tab || tab_drag_.starts.size() != tabs_.size()) return;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].get() != tab_drag_.tab) continue;
        const size_t target = pin_clamped_slot(tab_drag_.tab,
            tabdrag::target_index_visual(tab_drag_.starts, tab_drag_.sizes, i, tab_drag_.visual_start));
        if (target != i) tab_drag_move_to(target);
        return;
    }
}

// Runs once per frame while a tab is dragged. Scrolling moves the strip under a resting pointer, so the pointer's
// strip position is advanced by the same amount and the tab keeps rearranging.
void BrowserApp::tab_drag_autoscroll(gint64 now_us) {
    const double ms = tab_drag_.scroll_t ? std::clamp(static_cast<double>(now_us - tab_drag_.scroll_t) / 1000.0, 0.0, 50.0) : 0.0;
    tab_drag_.scroll_t = now_us;
    if (tab_drag_.out || tab_drag_.starts.empty() || !tab_scroll_) return;
    const bool vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
    const int len = vertical ? gtk_widget_get_allocated_height(tab_scroll_) : gtk_widget_get_allocated_width(tab_scroll_);
    const double step = tabdrag::edge_scroll_speed(tab_drag_.view, len) * ms;
    if (step == 0.0) return;
    auto* sw = reinterpret_cast<GtkScrolledWindow*>(tab_scroll_);
    GtkAdjustment* adj = vertical ? gtk_scrolled_window_get_vadjustment(sw) : gtk_scrolled_window_get_hadjustment(sw);
    const double lo = gtk_adjustment_get_lower(adj);
    const double hi = std::max(lo, gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj));
    const double before = gtk_adjustment_get_value(adj);
    const double after = std::clamp(before + (step < 0 ? std::floor(step) : std::ceil(step)), lo, hi);  // whole pixels
    if (after == before) return;
    gtk_adjustment_set_value(adj, after);
    tab_drag_.along += after - before;
    tab_drag_follow(tab_drag_.along);
    tab_drag_reorder();
}

// Captures the slot of every tab (strip coordinates along the axis, without any visual offset) and starts
// driving the dragged tab from the pointer.
void BrowserApp::tab_drag_begin_visual(BrowserTab* tab, const TabPointer& p) {
    tab_drag_.starts.clear();
    tab_drag_.sizes.clear();
    for (size_t i = 0; i < tabs_.size(); ++i) {
        GtkWidget* box = tabs_[i]->tab_box;
        gint bx = 0, by = 0;
        gtk_widget_translate_coordinates(box, tab_strip_, 0, 0, &bx, &by);
        int start = p.vertical ? by : bx;
        for (const auto& s : tab_slides_) if (s.tab == tabs_[i].get()) start -= s.applied;  // still easing from an earlier drag
        tab_drag_.starts.push_back(start);
        tab_drag_.sizes.push_back(p.vertical ? gtk_widget_get_allocated_height(box) : gtk_widget_get_allocated_width(box));
    }
    TabSlide* s = tab_slide_get(tab, p.vertical);
    if (!s) return;
    s->driven = true;
    s->easing = false;
    tab_on_top_ = tab;
    tab_drag_.along = p.along;
    tab_drag_.view = p.view;
    tab_drag_.scroll_t = 0;
    for (size_t i = 0; i < tabs_.size(); ++i)
        if (tabs_[i].get() == tab) tab_drag_.visual_start = tab_drag_.starts[i] + s->applied;
    tab_slide_ensure_tick();
}

// Where the dragged tab is drawn for this pointer position: grabbed point under the pointer, kept inside the strip.
void BrowserApp::tab_drag_follow(double along) {
    BrowserTab* tab = tab_drag_.tab;
    if (!tab) return;
    if (tab_drag_.starts.size() != tabs_.size()) {  // a tab was opened or closed mid-drag: re-measure
        TabPointer p;
        p.vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
        p.along = along;
        p.view = tab_drag_.view;
        tab_drag_begin_visual(tab, p);
        if (tab_drag_.starts.size() != tabs_.size()) return;
    }
    size_t di = tabs_.size();
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == tab) { di = i; break; }
    if (di >= tabs_.size() || tab_drag_.starts.empty()) return;
    // The tab is drawn only within its own group: pinned tabs at the start, the others behind them.
    const auto range = chrome::group_range(pinned_flags(), di);
    const size_t lo = std::min(range.first, tab_drag_.starts.size() - 1), hi = std::min(range.second, tab_drag_.starts.size() - 1);
    tab_drag_.visual_start = tabdrag::clamp_start(along - tab_drag_.grab, tab_drag_.starts[lo],
                                                  tab_drag_.starts[hi] + tab_drag_.sizes[hi], tab_drag_.sizes[di]);
}

// Moves the dragged tab to slot `target` in tabs_ and in the strip. The slots change at once; every tab whose slot
// moved keeps its on-screen position (offset = old offset - slot change) and eases to 0, so neighbours slide into
// place while the dragged tab stays under the pointer. With animations off the neighbours just jump.
void BrowserApp::tab_drag_move_to(size_t target) {
    BrowserTab* tab = tab_drag_.tab;
    if (!tab || target >= tabs_.size()) return;
    target = pin_clamped_slot(tab, target);
    size_t cur = tabs_.size();
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == tab) { cur = i; break; }
    if (cur >= tabs_.size() || cur == target) return;
    const bool model_ok = tab_drag_.starts.size() == tabs_.size() && tab_drag_.sizes.size() == tabs_.size();
    const bool vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
    tabdrag::Reordered r;
    if (model_ok) r = tabdrag::reorder_layout(tab_drag_.starts, tab_drag_.sizes, cur, target);
    if (model_ok && tab_slides_on()) {
        for (size_t i = 0; i < tabs_.size(); ++i) {
            if (i == cur || r.deltas[i] == 0) continue;
            TabSlide* s = tab_slide_get(tabs_[i].get(), vertical);
            if (!s) continue;
            const double off = s->offset - r.deltas[i];
            s->from = off;
            s->t0 = g_get_monotonic_time();
            s->easing = true;
            tab_slide_apply(*s, off);
        }
    }
    auto moving = std::move(tabs_[cur]);
    tabs_.erase(tabs_.begin() + static_cast<std::ptrdiff_t>(cur));
    tabs_.insert(tabs_.begin() + static_cast<std::ptrdiff_t>(target), std::move(moving));
    gtk_box_reorder_child(reinterpret_cast<GtkBox*>(tab_strip_), tab->tab_box, static_cast<gint>(target));
    if (!model_ok) return;
    tab_drag_.starts = r.starts;
    tab_drag_.sizes = r.sizes;
    // The dragged tab keeps following the pointer from its new slot (applied now so the layout pass of this frame sees it).
    if (TabSlide* d = tab_slide_get(tab, vertical)) tab_slide_apply(*d, tab_drag_.visual_start - tab_drag_.starts[target]);
    tab_slide_ensure_tick();
}

// ==================== TAB SLIDE OFFSETS ====================
// A tab is shifted along the strip by a per-widget CSS provider holding a margin pair (+offset at the start side,
// -offset at the end side), so its footprint in the strip does not change and the neighbours stay where they are.
BrowserApp::TabSlide* BrowserApp::tab_slide_get(BrowserTab* tab, bool vertical) {
    if (!tab || !tab->tab_box) return nullptr;
    for (auto& s : tab_slides_) if (s.tab == tab) return &s;
    TabSlide s;
    s.tab = tab;
    s.box = tab->tab_box;
    g_object_ref(s.box);
    s.vertical = vertical;
    GtkStyleContext* ctx = gtk_widget_get_style_context(s.box);
    GtkBorder m{0, 0, 0, 0};
    gtk_style_context_get_margin(ctx, gtk_style_context_get_state(ctx), &m);
    s.base_start = vertical ? m.top : m.left;
    s.base_end = vertical ? m.bottom : m.right;
    tab_slides_.push_back(s);
    return &tab_slides_.back();
}

void BrowserApp::tab_slide_apply(TabSlide& s, double offset) {
    s.offset = offset;
    const int off = static_cast<int>(std::lround(offset));
    if (off == s.applied) return;
    GtkStyleContext* ctx = gtk_widget_get_style_context(s.box);
    if (off == 0) {
        if (s.provider) {
            gtk_style_context_remove_provider(ctx, reinterpret_cast<GtkStyleProvider*>(s.provider));
            g_object_unref(s.provider);
            s.provider = nullptr;
        }
        s.applied = 0;
        return;
    }
    if (!s.provider) {
        s.provider = gtk_css_provider_new();
        gtk_style_context_add_provider(ctx, reinterpret_cast<GtkStyleProvider*>(s.provider),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    }
    const auto m = tabdrag::offset_margins(s.base_start, s.base_end, off);
    char css[160];
    std::snprintf(css, sizeof css, ".tab-item { margin-%s: %dpx; margin-%s: %dpx; }", s.vertical ? "top" : "left", m.first,
                  s.vertical ? "bottom" : "right", m.second);
    gtk_css_provider_load_from_data(s.provider, css, -1, nullptr);
    s.applied = off;
}

void BrowserApp::tab_slide_ease(TabSlide& s) {
    s.driven = false;
    s.from = s.offset;
    s.t0 = g_get_monotonic_time();
    s.easing = true;
}

void BrowserApp::tab_slide_drop(size_t index) {
    if (index >= tab_slides_.size()) return;
    TabSlide& s = tab_slides_[index];
    if (s.provider) {
        gtk_style_context_remove_provider(gtk_widget_get_style_context(s.box), reinterpret_cast<GtkStyleProvider*>(s.provider));
        g_object_unref(s.provider);
    }
    g_object_unref(s.box);
    tab_slides_.erase(tab_slides_.begin() + static_cast<std::ptrdiff_t>(index));
}

void BrowserApp::tab_slide_clear(BrowserTab* tab) {
    for (size_t i = tab_slides_.size(); i-- > 0;)
        if (!tab || tab_slides_[i].tab == tab) tab_slide_drop(i);
    if (tab_slides_.empty() && !tab_drag_.active && tab_slide_tick_ && tab_strip_) {
        const guint id = tab_slide_tick_;
        tab_slide_tick_ = 0;
        gtk_widget_remove_tick_callback(tab_strip_, id);
    }
}

void BrowserApp::tab_slide_ensure_tick() {
    if (tab_slide_tick_ || !tab_strip_) return;
    struct Tick { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; };
    tab_slide_tick_ = gtk_widget_add_tick_callback(tab_strip_, +[](GtkWidget*, GdkFrameClock* clock, gpointer d) -> gboolean {
        auto* t = static_cast<Tick*>(d);
        if (!t->alive || !t->alive->load()) return 0;
        if (t->app->tab_slide_step(gdk_frame_clock_get_frame_time(clock))) return 1;
        t->app->tab_slide_tick_ = 0;
        return 0;
    }, new Tick{this, app_alive_flag()}, +[](gpointer d) { delete static_cast<Tick*>(d); });
}

// One frame: the dragged tab goes where the pointer wants it, easing tabs advance. True while anything is left.
bool BrowserApp::tab_slide_step(gint64 now_us) {
    const bool dragging = tab_drag_.active && tab_drag_.tab;
    if (dragging) tab_drag_autoscroll(now_us);
    for (size_t i = tab_slides_.size(); i-- > 0;) {
        TabSlide& s = tab_slides_[i];
        if (!tab_alive(s.tab)) { tab_slide_drop(i); continue; }
        if (s.driven) {
            if (dragging && tab_drag_.tab == s.tab && tab_drag_.starts.size() == tabs_.size()) {
                for (size_t k = 0; k < tabs_.size(); ++k)
                    if (tabs_[k].get() == s.tab) { tab_slide_apply(s, tab_drag_.visual_start - tab_drag_.starts[k]); break; }
                continue;
            }
            tab_slide_ease(s);  // the drag ended without releasing this slide
        }
        if (s.easing) {
            const double ms = std::max(0.0, static_cast<double>(now_us - s.t0) / 1000.0);
            if (ms >= tabdrag::kSlideMs) { tab_slide_drop(i); continue; }
            tab_slide_apply(s, tabdrag::slide_offset(s.from, ms));
            continue;
        }
        tab_slide_drop(i);
    }
    return dragging || !tab_slides_.empty();
}

void BrowserApp::tab_drag_release(BrowserTab* tab, GdkEvent* event) {
    if (!tab_drag_.pressed || tab_drag_.tab != tab) return;
    if (!tab_drag_.active) {  // a plain click: the button's own "clicked" selects the tab
        tab_drag_.pressed = false;
        tab_drag_.tab = nullptr;
        return;
    }
    TabPointer p;
    if (tab_drag_pointer(tab, event, p)) {
        const int extent = p.vertical ? gtk_widget_get_allocated_width(tab_strip_) : gtk_widget_get_allocated_height(tab_strip_);
        tab_drag_.out = p.outside_window || tabdrag::pulled_out(p.across, extent);
    }
    tab_drag_.suppress_click = true;  // GtkButton emits "clicked" right after this handler returns
    tab_drag_end(true);
    auto alive = app_alive_flag();
    struct Clear { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; };
    g_idle_add(+[](gpointer d) -> gboolean {
        auto* c = static_cast<Clear*>(d);
        if (c->alive && c->alive->load()) c->app->tab_drag_.suppress_click = false;
        delete c;
        return 0;
    }, new Clear{this, alive});
}

void BrowserApp::tab_drag_end(bool commit_pull_out) {
    BrowserTab* tab = tab_drag_.tab;
    const bool was_active = tab_drag_.active;
    const bool out = tab_drag_.out;
    if (tab && was_active && tab_alive(tab))
        gtk_style_context_remove_class(gtk_widget_get_style_context(tab->tab_box), "tab-dragging");
    tab_drag_.tab = nullptr;
    tab_drag_.pressed = false;
    tab_drag_.active = false;
    tab_drag_.out = false;
    tab_drag_.starts.clear();
    tab_drag_.sizes.clear();
    // A normal drop: the dragged tab eases from the pointer into its slot (neighbours finish their own slides).
    // Anything else (pull-out, aborted drag, closed tab): every offset is removed at once.
    if (commit_pull_out && was_active && !out && tab && tab_alive(tab)) {
        for (size_t i = 0; i < tab_slides_.size(); ++i) {
            if (tab_slides_[i].tab != tab) continue;
            if (tab_slides_on()) tab_slide_ease(tab_slides_[i]); else tab_slide_drop(i);
            break;
        }
        if (tab_slides_on()) tab_slide_ensure_tick();
        else tab_slide_clear(nullptr);
    } else {
        tab_slide_clear(nullptr);
    }
    if (was_active) fit_tabs_to_window();  // skipped while the drag ran
    if (!(commit_pull_out && was_active && out && tab)) return;
    struct Out { BrowserApp* app; BrowserTab* tab; std::shared_ptr<std::atomic<bool>> alive; };
    // Deferred: closing the tab destroys the button whose release event is still being handled.
    g_idle_add(+[](gpointer d) -> gboolean {
        auto* o = static_cast<Out*>(d);
        if (o->alive && o->alive->load() && o->app->tab_alive(o->tab)) o->app->open_tab_in_new_window(o->tab);
        delete o;
        return 0;
    }, new Out{this, tab, app_alive_flag()});
}

// ==================== TAB HAND-OVER TO ANOTHER WINDOW ====================
// Wayland gives a client neither global window positions nor the pointer outside its own surfaces, so nothing here
// uses root coordinates. Once the pointer leaves the strip the press turns into a GTK drag whose payload is only
// "url\ntitle"; the compositor routes it to whichever window of this browser (any process) is under the pointer.
// Taker: that window's tab bar opens the url as a tab at the drop slot and finishes the drag (MOVE). Giver: a drag
// that ended without failing closes the tab here (the window too when it was the last tab). Dropped on nothing
// (NO_TARGET and friends) the tab opens in a new window as before; Escape does nothing.
void BrowserApp::tab_dnd_reset() {
    if (tab_dnd_.icon) gtk_widget_destroy(tab_dnd_.icon);
    if (tab_dnd_.tab && tab_alive(tab_dnd_.tab))
        gtk_style_context_remove_class(gtk_widget_get_style_context(tab_dnd_.tab->tab_box), "tab-dragging");
    tab_dnd_ = TabDnd{};
}

bool BrowserApp::tab_drag_handover(BrowserTab* tab, GdkEvent* event) {
    if (tab_dnd_.tab || !tab_alive(tab) || !tab->tab_btn || !event) return false;
    if (tab->tor_enabled || config_.tor_whole_browser) return false;  // Tor tabs never leave their window
    if (!tabdrag::transferable_url(tab->uri.empty() ? std::string("perow://home/") : tab->uri)) return false;
    const int hot_x = std::max(0, tab_drag_.off_x), hot_y = std::max(0, tab_drag_.off_y);
    const int icon_w = std::max(80, gtk_widget_get_allocated_width(tab->tab_box));
    const int icon_h = std::max(24, gtk_widget_get_allocated_height(tab->tab_box));
    tab_drag_end(false);  // the in-strip preview stops: slides are cleared and the tab sits in its slot again
    tab_dnd_ = TabDnd{};
    tab_dnd_.tab = tab;
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == tab) tab_dnd_.origin = i;
    gtk_style_context_add_class(gtk_widget_get_style_context(tab->tab_box), "tab-dragging");  // stays dimmed while carried
    GtkTargetEntry te{const_cast<gchar*>(tabdrag::kTabMime), 0, 0};
    GtkTargetList* targets = gtk_target_list_new(&te, 1);
    GdkDragContext* ctx = gtk_drag_begin_with_coordinates(tab->tab_btn, targets, GDK_ACTION_MOVE, 1, event, -1, -1);
    gtk_target_list_unref(targets);
    if (!ctx) {
        tab_dnd_reset();
        return false;
    }
    GtkWidget* icon = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_widget_set_name(icon, "tab-ghost");
    GtkWidget* lbl = gtk_label_new(gtk_label_get_text(reinterpret_cast<GtkLabel*>(tab->tab_label)));
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
    gtk_container_add(reinterpret_cast<GtkContainer*>(icon), lbl);
    gtk_widget_set_size_request(icon, icon_w, icon_h);
    gtk_widget_show_all(icon);
    gtk_drag_set_icon_widget(ctx, icon, std::min(hot_x, icon_w - 1), std::min(hot_y, icon_h - 1));
    tab_dnd_.icon = icon;
    return true;
}

// Source: what the other window gets. Only the address and a label.
void BrowserApp::tab_dnd_source_data(BrowserTab* tab, GtkSelectionData* data) {
    if (!data || tab_dnd_.tab != tab) return;
    const std::string title = !tab->custom_title.empty() ? tab->custom_title : tab->title;
    const std::string payload = tabdrag::encode_payload(tab->uri.empty() ? std::string("perow://home/") : tab->uri, title);
    if (payload.empty()) return;
    gtk_selection_data_set(data, gtk_selection_data_get_target(data), 8,
                           reinterpret_cast<const unsigned char*>(payload.data()), static_cast<gint>(payload.size()));
}

gboolean BrowserApp::tab_dnd_source_failed(BrowserTab* tab, gint result) {
    if (tab_dnd_.tab != tab) return 0;
    tab_dnd_.failed = true;
    tab_dnd_.pull_out = result != GTK_DRAG_RESULT_USER_CANCELLED && result != GTK_DRAG_RESULT_SUCCESS;
    return 1;  // handled here: no snap-back animation
}

void BrowserApp::tab_dnd_source_end(BrowserTab* tab) {
    if (tab_dnd_.tab != tab) return;
    const bool accepted = !tab_dnd_.failed && !tab_dnd_.dropped_here;  // dropped and finished by another window
    const bool pull_out = tab_dnd_.pull_out;
    const bool cancelled = tab_dnd_.failed && !pull_out;
    const size_t origin = tab_dnd_.origin;
    tab_dnd_reset();
    if (cancelled && !tabs_.empty()) tab_move_to_index(tab, std::min(origin, tabs_.size() - 1), true);
    if (!accepted && !pull_out) return;
    struct Done { BrowserApp* app; BrowserTab* tab; bool close; std::shared_ptr<std::atomic<bool>> alive; };
    // Deferred: the tab's button is still emitting this signal.
    g_idle_add(+[](gpointer d) -> gboolean {
        auto* o = static_cast<Done*>(d);
        if (o->alive && o->alive->load() && o->app->tab_alive(o->tab)) {
            if (o->close) o->app->close_tab(o->tab);  // the last tab closes the window and ends this process
            else o->app->open_tab_in_new_window(o->tab);
        }
        delete o;
        return 0;
    }, new Done{this, tab, accepted, app_alive_flag()});
}

// Destination: the tab bar (and the strip inside it) accepts the tab MIME type from any window.
// A page is no place for a tab. WebKit takes any drag that crosses it and leaves this one unanswered, after which the
// tab bar never hears of the drag again. So tab drags are refused here, before WebKit's own handler sees them.
void BrowserApp::refuse_tab_drops(GtkWidget* web_view) {
    g_signal_connect_data(web_view, "drag-motion", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkDragContext* ctx, gint, gint, guint time, gpointer) -> gboolean {
        const GdkAtom tab_mime = gdk_atom_intern(tabdrag::kTabMime, 0);
        for (GList* t = gdk_drag_context_list_targets(ctx); t; t = t->next) {  // list owned by the context
            if (reinterpret_cast<GdkAtom>(t->data) != tab_mime) continue;
            gdk_drag_status(ctx, 0, time);
            return 1;
        }
        return 0;
    }), nullptr, nullptr, 0);
}

void BrowserApp::setup_tab_drop_target() {
    if (!tab_bar_ || !tab_strip_) return;
    GtkTargetEntry te{const_cast<gchar*>(tabdrag::kTabMime), 0, 0};
    // [tabs] A96: besides its own tabs the strip takes a dropped link (text/uri-list) or text.
    GtkTargetEntry tes[4] = {te, {const_cast<gchar*>("text/uri-list"), 0, 1}, {const_cast<gchar*>("text/plain;charset=utf-8"), 0, 2},
                             {const_cast<gchar*>("UTF8_STRING"), 0, 3}};
    for (GtkWidget* w : {tab_bar_, tab_strip_}) {
        gtk_drag_dest_set(w, GTK_DEST_DEFAULT_MOTION, tes, 4, GDK_ACTION_MOVE | GDK_ACTION_COPY | GDK_ACTION_LINK);
        g_signal_connect_data(w, "drag-motion", reinterpret_cast<GCallback>(+[](GtkWidget* via, GdkDragContext*, gint x, gint y, guint, gpointer d) -> gboolean {
            static_cast<BrowserApp*>(d)->tab_dnd_dest_motion(via, x, y);
            return 0;  // GTK_DEST_DEFAULT_MOTION already answered the drag
        }), this, nullptr, 0);
        g_signal_connect_data(w, "drag-drop", reinterpret_cast<GCallback>(+[](GtkWidget* via, GdkDragContext* ctx, gint, gint, guint time, gpointer d) -> gboolean {
            return static_cast<BrowserApp*>(d)->tab_dnd_dest_drop(via, ctx, time);
        }), this, nullptr, 0);
        g_signal_connect_data(w, "drag-data-received", reinterpret_cast<GCallback>(+[](GtkWidget* via, GdkDragContext* ctx, gint x, gint y, GtkSelectionData* sel, guint, guint time, gpointer d) {
            static_cast<BrowserApp*>(d)->tab_dnd_dest_received(via, ctx, x, y, sel, time);
        }), this, nullptr, 0);
    }
}

void BrowserApp::tab_dnd_dest_motion(GtkWidget* via, gint x, gint y) {
    BrowserTab* tab = tab_dnd_.tab;  // set only while one of this window's own tabs is carried
    if (!tab || !tab_alive(tab) || config_.tab_drag_mode == "off") return;
    gint sx = x, sy = y;
    if (via != tab_strip_) gtk_widget_translate_coordinates(via, tab_strip_, x, y, &sx, &sy);
    std::vector<int> starts, sizes;
    if (!tab_layout(starts, sizes)) return;
    const bool vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].get() != tab) continue;
        tab_on_top_ = tab;
        tab_move_to_index(tab, tabdrag::target_index(starts, sizes, i, vertical ? sy : sx), true);
        return;
    }
}

gboolean BrowserApp::tab_dnd_dest_drop(GtkWidget* via, GdkDragContext* ctx, guint time) {
    {
        // [tabs] A96: a tab of ours is asked for first; otherwise the best link or text type the source offers.
        const GdkAtom tab_t = gdk_atom_intern(tabdrag::kTabMime, 0), uri_t = gdk_atom_intern("text/uri-list", 0),
                      txt_t = gdk_atom_intern("text/plain;charset=utf-8", 0), utf_t = gdk_atom_intern("UTF8_STRING", 0);
        bool has_tab = false, has_uri = false, has_txt = false, has_utf = false;
        for (GList* l = gdk_drag_context_list_targets(ctx); l; l = l->next) {
            const GdkAtom a = static_cast<GdkAtom>(l->data);
            if (a == tab_t) has_tab = true;
            else if (a == uri_t) has_uri = true;
            else if (a == txt_t) has_txt = true;
            else if (a == utf_t) has_utf = true;
        }
        if (!has_tab && (has_uri || has_txt || has_utf)) {
            gtk_drag_get_data(via, ctx, has_uri ? uri_t : has_txt ? txt_t : utf_t, time);
            return 1;
        }
    }
    gtk_drag_get_data(via, ctx, gdk_atom_intern(tabdrag::kTabMime, 0), time);  // answered in drag-data-received
    return 1;
}

void BrowserApp::tab_dnd_dest_received(GtkWidget* via, GdkDragContext* ctx, gint x, gint y, GtkSelectionData* data, guint time) {
    if (data && gtk_selection_data_get_target(data) != gdk_atom_intern(tabdrag::kTabMime, 0)) {
        // [tabs] A96: a link or text from another program or page. Not a tab: nothing here moves or closes.
        const gint n = gtk_selection_data_get_length(data);
        const unsigned char* bytes = n > 0 ? gtk_selection_data_get_data(data) : nullptr;
        std::string text;
        if (bytes) text.assign(reinterpret_cast<const char*>(bytes), std::min<size_t>(static_cast<size_t>(n), uitabs::kDropInputMaxBytes));
        const bool ok = !text.empty() && uitabs::classify_drop(text).kind != uitabs::DropAction::Kind::None;
        if (ok) tab_drop_external(via, x, y, text);
        gtk_drag_finish(ctx, ok, 0, time);
        return;
    }
    const gint len = data ? gtk_selection_data_get_length(data) : -1;
    const unsigned char* raw = len > 0 ? gtk_selection_data_get_data(data) : nullptr;
    const auto payload = tabdrag::decode_payload(reinterpret_cast<const char*>(raw), len > 0 ? static_cast<size_t>(len) : 0);
    if (!payload || !tab_strip_) {  // not ours or not safe: refuse, nothing opens
        gtk_drag_finish(ctx, 0, 0, time);
        return;
    }
    // Slot under the drop point. `via` is the tab bar or the strip: bring the point into strip coordinates.
    gint sx = x, sy = y;
    if (via != tab_strip_) gtk_widget_translate_coordinates(via, tab_strip_, x, y, &sx, &sy);
    const bool vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
    const double along = vertical ? sy : sx;
    std::vector<int> starts, sizes;
    const bool measured = tab_layout(starts, sizes);

    GtkWidget* src = gtk_drag_get_source_widget(ctx);  // non-null only for a drag that started in this process
    if (src) {
        // Dropped on this window's own strip: the tab simply goes to the slot under the pointer.
        BrowserTab* tab = tab_dnd_.tab;
        if (!tab || !tab_alive(tab) || gtk_widget_get_toplevel(src) != window_) {
            gtk_drag_finish(ctx, 0, 0, time);
            return;
        }
        tab_dnd_.dropped_here = true;
        if (measured && config_.tab_drag_mode != "off") {
            size_t cur = tabs_.size();
            for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == tab) { cur = i; break; }
            if (cur < tabs_.size()) tab_move_to_index(tab, tabdrag::target_index(starts, sizes, cur, along), true);
        }
        gtk_drag_finish(ctx, 1, 0, time);  // no delete: the tab stays
        return;
    }
    // From another window: open it here, under this window's own privacy mode, and slot it under the pointer.
    size_t slot = tabs_.size();
    if (measured && !tabs_.empty()) {
        starts.push_back(starts.back() + sizes.back());  // a stand-in for the new tab at the end
        sizes.push_back(100);
        slot = tabdrag::target_index(starts, sizes, tabs_.size(), along);
    }
    BrowserTab* nt = open_tab(payload->url, true);
    if (nt) tab_move_to_index(nt, std::min(slot, tabs_.size() - 1), false);
    gtk_drag_finish(ctx, 1, 1, time);  // success + delete: the other window closes its copy
}

// [tabs] A96: a link or text dropped on the strip. Onto a tab it loads there; onto empty space it opens a new tab.
// Only http, https and file addresses open; anything else is searched as text with the current engine.
void BrowserApp::tab_drop_external(GtkWidget* via, gint x, gint y, const std::string& data) {
    const uitabs::DropAction act = uitabs::classify_drop(data);
    if (act.kind == uitabs::DropAction::Kind::None) return;
    const std::string target = act.kind == uitabs::DropAction::Kind::OpenUrl ? act.value : config_.search_url_for(url_encode(act.value));
    BrowserTab* hit = nullptr;
    if (tab_strip_) {
        gint sx = x, sy = y;
        if (via != tab_strip_) gtk_widget_translate_coordinates(via, tab_strip_, x, y, &sx, &sy);
        const bool vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
        const int along = vertical ? sy : sx;
        std::vector<int> starts, sizes;
        if (tab_layout(starts, sizes)) {
            for (size_t i = 0; i < tabs_.size() && i < starts.size(); ++i)
                if (along >= starts[i] && along < starts[i] + sizes[i]) { hit = tabs_[i].get(); break; }
        }
    }
    if (hit && hit->web_view && !hit->udp) {  // a Driftline app tab keeps its page: the link opens beside it
        select_tab(hit);
        load_uri_in_tab(hit, target);
    } else {
        open_tab(target, true);
    }
}

// [tabs] B33 B52 A45: a press on the empty part of the tab strip (not on a tab, not on the + button). Middle click and
// double click open a new tab; right click shows the "Recently closed" menu. True = the press is used up.
bool BrowserApp::tab_strip_press(GdkEvent* ev) {
    if (!ev || !window_ || !tab_scroll_ || !gtk_widget_is_visible(tab_scroll_) || tabs_.empty()) return false;
    guint button = 0;
    gdk_event_get_button(ev, &button);
    const gint type = gdk_event_get_event_type(ev);
    const bool dbl = type == GDK_2BUTTON_PRESS && button == 1;
    const bool single = type == GDK_BUTTON_PRESS && (button == 2 || button == 3);
    if (!dbl && !single) return false;
    double rx = 0, ry = 0;
    gdk_event_get_root_coords(ev, &rx, &ry);
    gint ox = 0, oy = 0;
    gdk_window_get_origin(gtk_widget_get_window(window_), &ox, &oy);
    gint x = 0, y = 0;
    if (!gtk_widget_translate_coordinates(window_, tab_scroll_, static_cast<gint>(rx - ox), static_cast<gint>(ry - oy), &x, &y)) return false;
    GtkAllocation sa{};
    gtk_widget_get_allocation(tab_scroll_, &sa);
    if (x < 0 || y < 0 || x >= sa.width || y >= sa.height) return false;
    auto inside = [&](GtkWidget* w) {
        if (!w || !gtk_widget_is_visible(w)) return false;
        gint bx = 0, by = 0;
        if (!gtk_widget_translate_coordinates(w, tab_scroll_, 0, 0, &bx, &by)) return false;
        return x >= bx && y >= by && x < bx + gtk_widget_get_allocated_width(w) && y < by + gtk_widget_get_allocated_height(w);
    };
    for (const auto& t : tabs_) if (inside(t->tab_box)) return false;
    if (inside(new_tab_btn_)) return false;
    if (tab_row_ && inside(static_cast<GtkWidget*>(g_object_get_data(tab_row_, "tab-search-btn")))) return false;  // [fix] item 8
    if (button == 3) show_recent_closed_menu(ev);
    else open_tab(config_.new_tab_url(), true);
    return true;
}

// [tabs] A45: "Recently closed" submenu (last 10 entries of the closed-tabs store) on the strip and the + button.
// The titles come from web pages: they go into plain menu labels (no markup, no mnemonics), cut to 50 characters.
void BrowserApp::show_recent_closed_menu(GdkEvent* event) {
    if (!tab_scroll_) return;
    if (auto* old = static_cast<GtkWidget*>(g_object_get_data(tab_scroll_, "recent-closed-menu"))) {
        gtk_widget_destroy(old);
        g_object_set_data(tab_scroll_, "recent-closed-menu", nullptr);
    }
    GtkWidget* menu = gtk_menu_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(menu), "tab-menu");
    GtkWidget* head = gtk_menu_item_new_with_label("Recently closed");
    GtkWidget* sub = gtk_menu_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(sub), "tab-menu");
    gtk_menu_item_set_submenu(reinterpret_cast<GtkMenuItem*>(head), sub);
    gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(menu), head);
    const auto& items = g_closed_tabs.items();
    const size_t n = std::min(items.size(), uitabs::kRecentMenuEntries);
    struct Recent { BrowserApp* app; std::string url; int64_t closed_at; int index; };
    for (size_t i = 0; i < n; ++i) {
        const ClosedTab& c = items[i];
        GtkWidget* mi = gtk_menu_item_new_with_label(uitabs::recent_label(c.title, c.url).c_str());
        gtk_widget_set_tooltip_text(mi, uitabs::tab_tooltip(c.title, c.url).c_str());
        g_signal_connect_data(mi, "activate", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
            auto* r = static_cast<Recent*>(d);
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            r->app->restore_closed_entry(r->url, r->closed_at, r->index);
        }), new Recent{this, c.url, c.closed_at, c.index}, +[](gpointer d, void*) { delete static_cast<Recent*>(d); }, 0);
        gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(sub), mi);
    }
    if (n == 0) {
        GtkWidget* none = gtk_menu_item_new_with_label("No recently closed tabs");
        gtk_widget_set_sensitive(none, 0);
        gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(sub), none);
    }
    gtk_widget_show_all(menu);
    gtk_menu_attach_to_widget(reinterpret_cast<GtkMenu*>(menu), tab_scroll_, nullptr);
    g_object_set_data(tab_scroll_, "recent-closed-menu", menu);
    gtk_menu_popup_at_pointer(reinterpret_cast<GtkMenu*>(menu), event);
}

// [tabs] A45: reopens one entry of the closed-tabs store (found again by what identifies it, since the list may have
// changed while the menu was open) at its old place, pinned as before, like Ctrl+Shift+T.
void BrowserApp::restore_closed_entry(const std::string& url, int64_t closed_at, int index) {
    const auto& items = g_closed_tabs.items();
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].url != url || items[i].closed_at != closed_at || items[i].index != index) continue;
        const ClosedTab ct = items[i];
        g_closed_tabs.remove_at(i);
        closed_tabs_save();
        BrowserTab* t = open_tab(ct.url, true);
        if (t) {
            if (ct.pinned) set_tab_pinned(t, true, false);
            else if (ct.index >= 0 && static_cast<size_t>(ct.index) < tabs_.size()) tab_move_to_index(t, static_cast<size_t>(ct.index), false);
        }
        show_status_toast("REOPENED TAB: " + ct.url);
        return;
    }
    show_status_toast("That tab is no longer in the list.");
}

// ==================== TAB GROUPS (A55) ====================
// [tabs] A55: the model is tab_groups.hpp. The first tab (in strip order) of a group carries a chip with the group name;
// a click on it collapses the group to that tab and the open tab, or expands it. Grouped tabs get the class
// tab-grouped (accent-coloured top edge). Pinned tabs are never grouped. Groups live in memory; they are saved only
// next to the saved session (tab_groups_save) and never for private or Tor tabs.
void BrowserApp::tab_groups_refresh() {
    if (!tab_strip_) return;
    for (const auto& t : tabs_)
        if (t->pinned && tab_groups_.group_of(t->tab_id)) tab_groups_.unassign(t->tab_id);
    std::set<int> met;
    struct Chip { BrowserApp* app; BrowserTab* tab; };
    for (const auto& t : tabs_) {
        if (!t->tab_box) continue;
        GtkStyleContext* sc = gtk_widget_get_style_context(t->tab_box);
        const std::optional<int> g = tab_groups_.group_of(t->tab_id);
        if (!g) {
            gtk_style_context_remove_class(sc, "tab-grouped");
            if (t->group_chip) gtk_widget_hide(t->group_chip);
            gtk_widget_show(t->tab_box);
            continue;
        }
        gtk_style_context_add_class(sc, "tab-grouped");
        const bool first = met.insert(*g).second;
        if (first && t->tab_row) {
            if (!t->group_chip) {
                t->group_chip = gtk_button_new();
                gtk_style_context_add_class(gtk_widget_get_style_context(t->group_chip), "plain-btn");
                gtk_widget_set_focus_on_click(t->group_chip, 0);
                gtk_widget_set_valign(t->group_chip, GTK_ALIGN_CENTER);
                GtkWidget* lbl = gtk_label_new("");
                gtk_widget_show(lbl);
                gtk_container_add(reinterpret_cast<GtkContainer*>(t->group_chip), lbl);
                g_object_set_data(t->group_chip, "chip-label", lbl);
                gtk_widget_set_tooltip_text(t->group_chip, "Collapse or expand this group");
                // [fix3] 2: one toggle function; the mouse press toggles at once (a GtkButton only reports "clicked" after a full
                // press and release on it, which a tester's quick click did not produce), "clicked" stays for the keyboard.
                // A press is used up here, so one mouse click never toggles twice.
                auto toggle = +[](Chip* c) {
                    if (!app_alive_flag() || !app_alive_flag()->load() || !c->app->tab_alive(c->tab)) return;
                    if (const auto grp = c->app->tab_groups_.group_of(c->tab->tab_id)) {
                        c->app->tab_groups_.set_collapsed(*grp, !c->app->tab_groups_.collapsed(*grp));
                        c->app->tab_groups_refresh();
                    }
                };
                static auto toggle_fn = toggle;
                g_signal_connect_data(t->group_chip, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
                    toggle_fn(static_cast<Chip*>(d));
                }), new Chip{this, t.get()}, +[](gpointer d, void*) { delete static_cast<Chip*>(d); }, 0);
                gtk_widget_add_events(t->group_chip, GDK_BUTTON_PRESS_MASK);
                g_signal_connect_data(t->group_chip, "button-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
                    guint button = 0;
                    gdk_event_get_button(ev, &button);
                    if (button != 1) return 0;
                    if (gdk_event_get_event_type(ev) == GDK_BUTTON_PRESS) toggle_fn(static_cast<Chip*>(d));
                    return 1;  // also the second press of a double click
                }), new Chip{this, t.get()}, +[](gpointer d, void*) { delete static_cast<Chip*>(d); }, 0);
                gtk_box_pack_start(reinterpret_cast<GtkBox*>(t->tab_row), t->group_chip, 0, 0, 0);
                gtk_box_reorder_child(reinterpret_cast<GtkBox*>(t->tab_row), t->group_chip, 0);
            }
            gtk_label_set_text(reinterpret_cast<GtkLabel*>(g_object_get_data(t->group_chip, "chip-label")),
                               fix3::chip_text(uitabs::group_chip_label(tab_groups_.name(*g)), tab_groups_.collapsed(*g)).c_str());  // [fix3] 2
            gtk_widget_show(t->group_chip);
        } else if (t->group_chip) {
            gtk_widget_hide(t->group_chip);
        }
        gtk_widget_set_visible(t->tab_box, uitabs::group_tab_visible(tab_groups_.collapsed(*g), first, t.get() == current_tab_));
    }
}

void BrowserApp::tab_group_assign(BrowserTab* tab, int group) {
    if (!tab_alive(tab) || tab->pinned) return;
    tab_groups_.assign(tab->tab_id, group);
    const std::optional<int> now = tab_groups_.group_of(tab->tab_id);
    if (!now || *now != group) return;  // the group is gone
    std::vector<size_t> others;
    size_t cur = 0;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].get() == tab) cur = i;
        else if (tab_groups_.group_of(tabs_[i]->tab_id) == group) others.push_back(i);
    }
    const size_t slot = uitabs::group_join_slot(cur, others);  // the group's tabs stay side by side
    if (slot != cur) tab_move_to_index(tab, slot, true);
    tab_groups_refresh();
}

void BrowserApp::tab_group_new(BrowserTab* tab) {
    if (!tab_alive(tab) || tab->pinned || !tab->tab_btn) return;
    GtkWidget* pop = gtk_popover_new(tab->tab_btn);
    gtk_style_context_add_class(gtk_widget_get_style_context(pop), "menu-popover");
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(entry), "Group name");
    gtk_entry_set_width_chars(reinterpret_cast<GtkEntry*>(entry), 24);
    gtk_entry_set_max_length(reinterpret_cast<GtkEntry*>(entry), static_cast<gint>(uitabs::kGroupNameChars));
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), entry, 1, 1, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(pop), box);
    // [fix2] 5: one commit function; "activate" and an explicit Return / KP_Enter key press both call it, and it runs once.
    struct Nm {
        BrowserApp* app; BrowserTab* tab; GtkWidget* pop; bool done;
        static void commit(GtkEntry* e, Nm* n) {
            if (n->done) return;
            n->done = true;
            if (app_alive_flag() && app_alive_flag()->load() && n->app->tab_alive(n->tab)) {
                const gchar* typed = gtk_entry_get_text(e);
                const int g = n->app->tab_groups_.create(uitabs::clean_group_name(typed ? typed : ""));
                if (g) n->app->tab_group_assign(n->tab, g);
            }
            gtk_popover_popdown(reinterpret_cast<GtkPopover*>(n->pop));
        }
    };
    auto* nm = new Nm{this, tab, pop, false};
    g_signal_connect_data(entry, "activate", reinterpret_cast<GCallback>(+[](GtkEntry* e, gpointer d) {
        Nm::commit(e, static_cast<Nm*>(d));
    }), nm, +[](gpointer d, void*) { delete static_cast<Nm*>(d); }, 0);
    g_signal_connect_data(entry, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget* w, GdkEvent* ev, gpointer d) -> gboolean {
        guint keyval = 0;
        gdk_event_get_keyval(ev, &keyval);
        if (keyval != GDK_KEY_Return && keyval != GDK_KEY_KP_Enter) return 0;
        Nm::commit(reinterpret_cast<GtkEntry*>(w), static_cast<Nm*>(d));
        return 1;  // handled: the entry does not also emit "activate"
    }), nm, nullptr, 0);
    gtk_widget_show_all(pop);
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(pop));
    gtk_widget_grab_focus(entry);
}

// Groups are written next to the saved session (same file rules: only when "reopen my tabs" is on, never in whole-browser
// Tor mode, never a private, Tor or Driftline tab), by position in the order the session is read back.
void BrowserApp::tab_groups_save() {
    const fs::path path = fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt";
    std::error_code ec;
    std::vector<uitabs::SessionTabInfo> strip;
    for (const auto& t : tabs_)
        strip.push_back({t->tab_id, t->pinned, !t->isolated && !t->tor_enabled && !t->udp && port::reopenable_url(t->uri)});
    const std::string text = tab_groups_.serialize_by_position(uitabs::session_order(strip));
    if (!config_.restore_tabs || config_.tor_whole_browser || text.find("\nt ") == std::string::npos) {
        fs::remove(path, ec);
        return;
    }
    {
        std::ofstream create(path, std::ios::binary | std::ios::trunc);  // created, then closed to restrict it
    }
    fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

void BrowserApp::tab_groups_load(const std::vector<uint64_t>& new_tab_ids_in_session_order) {
    if (!config_.restore_tabs || config_.tor_whole_browser) return;
    std::ifstream in(fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", std::ios::binary);
    if (!in) return;
    std::string text(65536, '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<size_t>(in.gcount()));
    tab_groups_ = TabGroups::parse_by_position(text, new_tab_ids_in_session_order);
    tab_groups_refresh();
}

// ==================== TAB HOVER CARD (A75) ====================
// [tabs] A75: a small non-modal popover under the tab: full title, host and, for web pages of normal tabs, a picture of the
// page (the tab switcher's capture, reused for 30 s, kept in memory only). Not for private or Tor tabs, nor built-in
// pages (ui_tabs.hpp hover_snapshot_allowed): those show title and host only. With animations off the plain tooltip stays.
void BrowserApp::hover_card_arm(BrowserTab* tab) {
    hover_card_hide();
    if (!tab_alive(tab) || !animations_enabled()) return;
    hover_tab_ = tab;
    hover_timer_ = g_timeout_add(static_cast<guint>(uitabs::kHoverCardDelayMs), +[](gpointer d) -> gboolean {
        if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
        auto* app = static_cast<BrowserApp*>(d);
        app->hover_timer_ = 0;
        if (app->hover_tab_) app->hover_card_show(app->hover_tab_);
        return 0;
    }, this);
}

void BrowserApp::hover_card_hide() {
    if (hover_timer_) { g_source_remove(hover_timer_); hover_timer_ = 0; }
    if (hover_pop_) gtk_widget_destroy(hover_pop_);
    hover_pop_ = hover_box_ = hover_img_ = nullptr;
    hover_tab_ = nullptr;
}

void BrowserApp::hover_card_show(BrowserTab* tab) {
    if (!tab_alive(tab) || !tab->tab_btn || tab_drag_.active || tab_dnd_.tab) return;
    if (hover_pop_) gtk_widget_destroy(hover_pop_);
    hover_pop_ = hover_box_ = hover_img_ = nullptr;
    hover_pop_ = gtk_popover_new(tab->tab_btn);
    auto* pop = reinterpret_cast<GtkPopover*>(hover_pop_);
    gtk_style_context_add_class(gtk_widget_get_style_context(hover_pop_), "menu-popover");
    gtk_popover_set_modal(pop, 0);
    const chrome::Place place = chrome::place_of(config_.beta.get(beta::kTabPosition));
    gtk_popover_set_position(pop, place == chrome::Place::Bottom ? GTK_POS_TOP : place == chrome::Place::Left ? GTK_POS_RIGHT : GTK_POS_BOTTOM);
    hover_box_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    const std::string title = !tab->custom_title.empty() ? tab->custom_title : !tab->title.empty() ? tab->title : tab->uri;
    GtkWidget* tl = gtk_label_new(uitabs::plain_line(title, 120).c_str());  // gtk_label_new: plain text, never markup
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(tl), 0.0f);
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(tl), 3);
    gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(tl), 36);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(hover_box_), tl, 0, 0, 0);
    // [gaps] B51: the second line is the address (middle-ellipsised; a built-in page only by its name), else the host as before
    std::string host = tab->uri.rfind("file://", 0) == 0 ? std::string("Local file") : uitabs::hover_host(tab->uri);
    if (tab->uri.rfind("file://", 0) != 0) { const std::string addr = ui_gaps::tab_address_line(tab->uri); if (!addr.empty()) host = addr; }
    if (!host.empty()) {
        GtkWidget* hl = gtk_label_new(host.c_str());
        gtk_style_context_add_class(gtk_widget_get_style_context(hl), "menu-key");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(hl), 0.0f);
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(hl), 3);
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(hl), static_cast<gint>(ui_gaps::kTabAddressChars));  // [gaps] B51
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(hover_box_), hl, 0, 0, 0);
    }
    if (tab->web_view && uitabs::hover_snapshot_allowed(tab->uri, tab->isolated, tab->tor_enabled || config_.tor_whole_browser)) {
        const auto age = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - tab->last_thumb).count();
        if (tab->thumb && uitabs::hover_snapshot_fresh(age)) {
            hover_img_ = gtk_image_new_from_pixbuf(tab->thumb);
            gtk_box_pack_start(reinterpret_cast<GtkBox*>(hover_box_), hover_img_, 0, 0, 0);
        } else {
            capture_tab_thumb(tab, true);  // the picture joins the open card in hover_card_thumb_ready
        }
    }
    gtk_container_add(reinterpret_cast<GtkContainer*>(hover_pop_), hover_box_);
    gtk_widget_show_all(hover_box_);
    gtk_popover_popup(pop);
}

void BrowserApp::hover_card_thumb_ready(BrowserTab* tab) {
    if (!tab || tab != hover_tab_ || !hover_pop_ || !hover_box_ || hover_img_ || !tab->thumb) return;
    if (!uitabs::hover_snapshot_allowed(tab->uri, tab->isolated, tab->tor_enabled || config_.tor_whole_browser)) return;
    hover_img_ = gtk_image_new_from_pixbuf(tab->thumb);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(hover_box_), hover_img_, 0, 0, 0);
    gtk_widget_show(hover_img_);
}

// ==================== TAB ORDER, SELECTION AND STYLES ====================
// Slot geometry of every tab along the strip axis (without any slide offset). False until every tab is laid out.
bool BrowserApp::tab_layout(std::vector<int>& starts, std::vector<int>& sizes) const {
    starts.clear();
    sizes.clear();
    if (!tab_strip_) return false;
    const bool vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
    for (const auto& t : tabs_) {
        GtkWidget* box = t->tab_box;
        const int size = vertical ? gtk_widget_get_allocated_height(box) : gtk_widget_get_allocated_width(box);
        if (size <= 1) return false;
        gint bx = 0, by = 0;
        gtk_widget_translate_coordinates(box, tab_strip_, 0, 0, &bx, &by);
        int start = vertical ? by : bx;
        for (const auto& s : tab_slides_) if (s.tab == t.get()) start -= s.applied;
        starts.push_back(start);
        sizes.push_back(size);
    }
    return true;
}

// Moves `tab` to slot `target` in tabs_ and in the strip. With `animate`, every tab whose slot changed (the moved
// one included) starts at its old place and eases into the new one.
void BrowserApp::tab_move_to_index(BrowserTab* tab, size_t target, bool animate) {
    target = pin_clamped_slot(tab, target);  // a drop never crosses the border of the pinned group
    size_t cur = tabs_.size();
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == tab) { cur = i; break; }
    if (cur >= tabs_.size() || target >= tabs_.size() || cur == target) return;
    std::vector<int> starts, sizes;
    const bool measured = tab_layout(starts, sizes);
    bool slid = false;
    if (animate && measured && tab_slides_on()) {
        const bool vertical = gtk_orientable_get_orientation(reinterpret_cast<GtkOrientable*>(tab_strip_)) == GTK_ORIENTATION_VERTICAL;
        const tabdrag::Reordered r = tabdrag::reorder_layout(starts, sizes, cur, target);
        for (size_t i = 0; i < tabs_.size(); ++i) {
            if (r.deltas[i] == 0) continue;
            TabSlide* s = tab_slide_get(tabs_[i].get(), vertical);
            if (!s) continue;
            const double off = s->offset - r.deltas[i];
            s->from = off;
            s->t0 = g_get_monotonic_time();
            s->easing = true;
            tab_slide_apply(*s, off);
            slid = true;
        }
    }
    auto moving = std::move(tabs_[cur]);
    tabs_.erase(tabs_.begin() + static_cast<std::ptrdiff_t>(cur));
    tabs_.insert(tabs_.begin() + static_cast<std::ptrdiff_t>(target), std::move(moving));
    gtk_box_reorder_child(reinterpret_cast<GtkBox*>(tab_strip_), tab->tab_box, static_cast<gint>(target));
    if (slid) tab_slide_ensure_tick();
    tab_groups_refresh();  // [tabs] A55: the first tab of a group may have changed
}

// Opens `tab`'s page in a new window and closes it here (never the last tab: then the window just gets a copy).
// Tor tabs stay: the new window starts without session privacy controls and would show the real address.
void BrowserApp::open_tab_in_new_window(BrowserTab* tab) {
    if (!tab_alive(tab)) return;
    if (tab->tor_enabled || config_.tor_whole_browser) {
        show_status_toast("Tor tabs stay in this window.", 4000);
        return;
    }
    const std::string url = tab->uri.empty() ? std::string("perow://home/") : tab->uri;
    if (!spawn_browser_window(url)) {
        show_status_toast("Could not open a new window.", 5000);
        return;
    }
    show_status_toast("Opened in a new window", 4000);
    if (tabs_.size() > 1) close_tab(tab);
}

void BrowserApp::cycle_tab(int delta) {
    if (tabs_.size() <= 1 || !current_tab_) return;
    size_t cur = 0;
    for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == current_tab_) { cur = i; break; }
    size_t next = (cur + tabs_.size() + static_cast<size_t>(delta)) % tabs_.size();
    select_tab(tabs_[next].get());
}

void BrowserApp::select_tab_index(size_t index) {
    if (index < tabs_.size()) select_tab(tabs_[index].get());
}

BrowserTab* BrowserApp::active_tab() const { return current_tab_; }

void BrowserApp::adjust_zoom(double delta, bool reset) {
    if (!current_tab_ || !current_tab_->web_view) return;
    // Per-site memory: not for isolated or Tor tabs. Ctrl+0 forgets the site and returns to the default zoom.
    const bool remember = !current_tab_->isolated && !current_tab_->tor_enabled && !config_.tor_whole_browser;
    const std::string zhost = remember ? SitePrefs::host_of(current_tab_->uri) : std::string();
    current_tab_->zoom_level = reset ? std::clamp(config_.default_zoom, 0.5, 2.5) : std::clamp(current_tab_->zoom_level + delta, 0.5, 2.5);
    if (!zhost.empty() && current_tab_->uri.rfind("perow://", 0) != 0) {
        if (reset) g_site_prefs.clear_zoom(zhost);
        else g_site_prefs.set_zoom(zhost, current_tab_->zoom_level);
        site_prefs_save();
    }
    webkit_web_view_set_zoom_level(current_tab_->web_view, std::clamp(current_tab_->zoom_level * config_.ui_scale, 0.5, 3.0));
    show_status_toast("ZOOM: " + std::to_string(static_cast<int>(std::round(current_tab_->zoom_level * 100.0))) + "%", 2500);
    keys_zoom_chip_set(current_tab_->zoom_level, config_.default_zoom);  // [keys] B60
}

void BrowserApp::update_tab_styles() {
    for (const auto& t : tabs_) {
        GtkStyleContext* sc = gtk_widget_get_style_context(t->tab_box);
        if (t.get() == current_tab_) gtk_style_context_add_class(sc, "tab-active");
        else gtk_style_context_remove_class(sc, "tab-active");
        if (t.get() == split_tab_) gtk_style_context_add_class(sc, "tab-split");
        else gtk_style_context_remove_class(sc, "tab-split");
        if (t->pinned) gtk_style_context_add_class(sc, "tab-pinned");
        else gtk_style_context_remove_class(sc, "tab-pinned");
        if (t->web_view && tab_extra(t->web_view).sleeping) gtk_style_context_add_class(sc, "tab-asleep");  // [gaps] A77: unloaded = dimmed label
        else gtk_style_context_remove_class(sc, "tab-asleep");
        if (t->tor_enabled || config_.tor_whole_browser) {
            gtk_style_context_add_class(sc, "tab-tor");
            gtk_style_context_remove_class(sc, "tab-iso");
        } else if (t->isolated) {
            gtk_style_context_add_class(sc, "tab-iso");
            gtk_style_context_remove_class(sc, "tab-tor");
        } else {
            gtk_style_context_remove_class(sc, "tab-iso");
            gtk_style_context_remove_class(sc, "tab-tor");
        }
    }
    tab_groups_refresh();  // [tabs] A55
    fit_tabs_to_window();
}

void BrowserApp::update_nav_buttons() {
    if (g_link_bar) gtk_widget_hide(g_link_bar);  // [keys] A31: a tab switch or a page load ends the hover
    keys_zoom_chip_set(current_tab_ ? current_tab_->zoom_level : config_.default_zoom, config_.default_zoom);  // [keys] B60
    if (!current_tab_ || !current_tab_->web_view) {
        gtk_widget_set_sensitive(back_btn_, 0);
        gtk_widget_set_sensitive(forward_btn_, 0);
        return;
    }
    gtk_widget_set_sensitive(back_btn_, webkit_web_view_can_go_back(current_tab_->web_view));
    gtk_widget_set_sensitive(forward_btn_, webkit_web_view_can_go_forward(current_tab_->web_view));
    gtk_icons::set(static_cast<GtkWidget*>(g_object_get_data(reload_btn_, "icon")), page_is_loading_ ? "x" : "rotate-cw");
    // [keys] B34 / B82: the tooltip follows the button's role (the icon switch above already exists)
    gtk_widget_set_tooltip_text(reload_btn_, page_is_loading_ ? "Stop loading (Esc)" : "Reload (Ctrl+R), Shift+click to bypass cache");
}

// ==================== PASSWORDS AND PDF ====================
// https only, vault unlocked, exact host. Runs in its own script world: the page sees only the filled
// fields, never a bridge or the vault.
void BrowserApp::fill_password(const std::string& entry_id) {
    if (!config_.password_manager_enabled) {
        show_status_toast("Password Manager is turned off.", 4000);
        return;
    }
    if (!current_tab_ || !current_tab_->web_view) return;
    const char* raw = webkit_web_view_get_uri(current_tab_->web_view);
    const std::string uri = raw ? raw : "";
    if (uri.rfind("https://", 0) != 0) {
        show_status_toast("Passwords are only filled on https pages.", 4000);
        return;
    }
    if (!vault_ || !vault_->unlocked()) {
        show_status_toast("Unlock your passwords first.", 4000);
        open_tab("perow://passwords/", true);
        return;
    }
    const std::string host = Vault::normalize_host(uri);
    std::vector<VaultEntry> matches = vault_->for_host(host);
    std::string script;
    for (const auto& e : matches) {
        if (entry_id.empty() || e.id == entry_id) {
            script = build_vault_fill_script(host, e.username, e.password);
            break;
        }
    }
    Vault::wipe(matches);
    if (script.empty()) {
        show_status_toast("No saved password for " + (host.empty() ? std::string("this site") : host), 4000);
        return;
    }
    struct FillCtx { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; };
    webkit_web_view_evaluate_javascript(
        current_tab_->web_view, script.c_str(), -1, "horeyeus_vault", nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer data) {
            std::unique_ptr<FillCtx> c(static_cast<FillCtx*>(data));
            GError* err = nullptr;
            JSCValue* val = webkit_web_view_evaluate_javascript_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
            if (err) g_error_free(err);
            std::string result;
            if (val && jsc_value_is_string(val)) {
                gchar* s = jsc_value_to_string(val);
                if (s) { result = s; g_free(s); }
            }
            if (!c->alive || !c->alive->load()) return;
            c->app->show_status_toast(result == "ok" ? "PASSWORD FILLED"
                                      : result == "nofield" ? "No password field found on this page."
                                                            : "Password not filled.", 4000);
        },
        new FillCtx{this, app_alive_flag()});
    Vault::wipe(script);
}

void BrowserApp::open_file_dialog() {
    GtkFileChooserNative* dlg = gtk_file_chooser_native_new("Open file", reinterpret_cast<GtkWindow*>(window_),
                                                            0 /* GTK_FILE_CHOOSER_ACTION_OPEN */, "_Open", "_Cancel");
    auto offer = [dlg](const char* name, const std::vector<std::string>& endings) {
        GtkFileFilter* filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, name);
        for (const auto& e : endings) gtk_file_filter_add_pattern(filter, open_file::glob(e).c_str());
        gtk_file_chooser_add_filter(reinterpret_cast<GtkFileChooser*>(dlg), filter);
    };
    offer("Files PEROW can show", open_file::patterns());  // the first filter is the one chosen at the start
    offer("PDF documents", {"pdf"});
    std::string path;
    if (gtk_native_dialog_run(reinterpret_cast<GtkNativeDialog*>(dlg)) == -3 /* GTK_RESPONSE_ACCEPT */) {
        gchar* name = gtk_file_chooser_get_filename(reinterpret_cast<GtkFileChooser*>(dlg));
        if (name) { path = name; g_free(name); }
    }
    g_object_unref(dlg);
    if (!path.empty() && open_file::showable(path)) { open_tab(path_to_file_uri(path), true); return; }
    // A name typed into the chooser can get past its filter.
    if (!path.empty()) show_status_toast("PEROW cannot show this kind of file.", 5000);
    if (current_tab_ && current_tab_->web_view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
}

// ---- AI companion ---------------------------------------------------------------------------------------
void BrowserApp::on_ai_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_ai_panel();
}

void BrowserApp::open_ai_page() {
    if (current_tab_ && current_tab_->uri.rfind("http", 0) == 0) ai_last_page_ = current_tab_->uri;
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://ai", 0) == 0) { select_tab(t.get()); return; }
    }
    open_tab("perow://ai/", true);
}

// ---- AI drop-down panel ---------------------------------------------------------------------------------
// One web view for the whole session: created the first time the panel opens, then only shown and hidden by its
// popover. Closing the panel never stops an answer (the AI service runs on its own), and reopening shows the
// conversation where it was because the page keeps its own state and asks for the status again.
void BrowserApp::ensure_ai_panel_view() {
    if (ai_panel_tab_ && ai_panel_tab_->web_view) return;
    auto tab = std::make_unique<BrowserTab>();
    tab->uri = ai_panel::kPanelUrl;
    tab->title = "PEROW AI";
    // The same user-content-manager set-up an internal tab gets in rebuild_tab_webview: the "horeyeus" bridge handler,
    // passkey shim and the user scripts. The shared web context is used (the AI page needs no isolated session).
    tab->content_manager = webkit_user_content_manager_new();
    webkit_user_content_manager_register_script_message_handler(tab->content_manager, "horeyeus");
    horeyeus_signal_connect(tab->content_manager, "script-message-received::horeyeus", reinterpret_cast<GCallback>(on_script_message), this);
    if (passkeys_) passkeys_->attach(tab->content_manager);
    ai_panel_tab_ = std::move(tab);
    rebuild_user_scripts();  // also fills the panel's content manager
    BrowserTab* holder = ai_panel_tab_.get();
    holder->web_view = reinterpret_cast<WebKitWebView*>(
        g_object_new(webkit_web_view_get_type(), "web-context", web_ctx_, "user-content-manager", holder->content_manager, nullptr));
    WebKitSettings* settings = webkit_web_view_get_settings(holder->web_view);
    if (settings) {
        apply_media_settings(settings);
        webkit_settings_set_user_agent(settings, build_user_agent().c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(settings, 0);
    }
    webkit_web_view_set_zoom_level(holder->web_view, std::clamp(config_.ui_scale, 0.5, 3.0));
    refuse_tab_drops(reinterpret_cast<GtkWidget*>(holder->web_view));

    // Links never open inside the panel: they go to real tabs (the panel may only show the AI page).
    horeyeus_signal_connect(holder->web_view, "decide-policy", reinterpret_cast<GCallback>(+[](WebKitWebView*, WebKitPolicyDecision* decision,
                                                                                               WebKitPolicyDecisionType type, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
        if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) return 0;
        auto* nav = reinterpret_cast<WebKitNavigationPolicyDecision*>(decision);
        WebKitNavigationAction* action = webkit_navigation_policy_decision_get_navigation_action(nav);
        WebKitURIRequest* req = action ? webkit_navigation_action_get_request(action) : nullptr;
        const gchar* uri_c = req ? webkit_uri_request_get_uri(req) : nullptr;
        if (!uri_c) return 0;
        const std::string uri = uri_c;
        if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && ai_panel::stays_in_panel(uri)) return 0;
        webkit_policy_decision_ignore(decision);
        if (is_web_uri(uri) || uri.rfind("perow://", 0) == 0 || has_legacy_scheme(uri)) {
            app->close_ai_panel();
            app->open_tab(uri, true);
        }
        return 1;
    }), this);
    horeyeus_signal_connect(holder->web_view, "create", reinterpret_cast<GCallback>(+[](WebKitWebView*, WebKitNavigationAction* action, gpointer d) -> GtkWidget* {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return nullptr;
        WebKitURIRequest* req = action ? webkit_navigation_action_get_request(action) : nullptr;
        const gchar* uri_c = req ? webkit_uri_request_get_uri(req) : nullptr;
        if (uri_c && (is_web_uri(uri_c) || std::string(uri_c).rfind("perow://", 0) == 0 || has_legacy_scheme(uri_c))) {
            app->close_ai_panel();
            app->open_tab(uri_c, true);
        }
        return nullptr;
    }), this);
    // Escape (and the AI shortcut again) close the panel even while the page has the keyboard focus.
    horeyeus_signal_connect(holder->web_view, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* event, gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
        guint keyval = 0, state = 0;
        gdk_event_get_keyval(event, &keyval);
        gdk_event_get_state(event, &state);
        const bool ctrl = (state & GDK_CONTROL_MASK) != 0, shift = (state & GDK_SHIFT_MASK) != 0;
        const bool alt = (state & GDK_MOD1_MASK) != 0, super = (state & GDK_SUPER_MASK) != 0;
        if (keyval == GDK_KEY_Escape && !ctrl && !alt) { app->close_ai_panel(); return 1; }
        const gchar* raw_name = gdk_keyval_name(keyval);
        if (app->keymap_.match(ctrl, alt, shift, super, keybinds::key_from_display(raw_name ? raw_name : "")) == "ai_panel") {
            app->close_ai_panel();
            return 1;
        }
        return 0;
    }), this);
    horeyeus_signal_connect(holder->web_view, "load-changed", reinterpret_cast<GCallback>(+[](WebKitWebView* view, WebKitLoadEvent ev, gpointer d) {
        auto* app = static_cast<BrowserApp*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        if (app->passkeys_) app->passkeys_->on_load_event(view, ev);
    }), this);
    horeyeus_signal_connect(holder->web_view, "web-process-terminated", reinterpret_cast<GCallback>(+[](WebKitWebView* view, gint, gpointer d) {
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        (void)d;
        webkit_web_view_reload(view);  // the chat itself lives in the AI service, the page asks for it again
    }), this);

    ai_panel_page_key_ = std::hash<std::string>{}(build_ai_page_html(config_, true) + config_.ui_language);
    webkit_web_view_load_uri(holder->web_view, ai_panel::kPanelUrl);
}

// The panel page has its colours, language and scale baked in: load it again when one of them changed.
void BrowserApp::refresh_ai_panel_if_stale() {
    if (!ai_panel_tab_ || !ai_panel_tab_->web_view) return;
    const size_t key = std::hash<std::string>{}(build_ai_page_html(config_, true) + config_.ui_language);
    if (key == ai_panel_page_key_) return;
    ai_panel_page_key_ = key;
    webkit_web_view_reload(ai_panel_tab_->web_view);
}

void BrowserApp::toggle_ai_panel() {
    // A click on the AI button while the panel is open first dismisses the popover (click outside), so that click
    // counts as "close" and must not open it again.
    if (ai_panel_pop_ && gtk_widget_get_visible(ai_panel_pop_)) { close_ai_panel(); return; }
    if (ai_panel_closed_us_ && g_get_monotonic_time() - ai_panel_closed_us_ < 250 * 1000) return;
    open_ai_panel();
}

void BrowserApp::close_ai_panel() {
    if (ai_panel_pop_ && gtk_widget_get_visible(ai_panel_pop_)) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(ai_panel_pop_));
}

void BrowserApp::open_ai_panel() {
    if (!window_) return;
    // Same context as the AI tab: the page the user was on is what "Research this page" refers to.
    if (current_tab_ && current_tab_->uri.rfind("http", 0) == 0) ai_last_page_ = current_tab_->uri;
    ensure_ai_panel_view();
    if (!ai_panel_tab_ || !ai_panel_tab_->web_view) return;
    // Under the AI button; when the toolbar is narrow and hides it, under the menu button or the address bar.
    GtkWidget* anchor = nullptr;
    for (GtkWidget* w : {ai_btn_, menu_btn_, url_entry_}) {
        if (w && gtk_widget_is_visible(w)) { anchor = w; break; }
    }
    if (!anchor) return;
    GtkWidget* view = reinterpret_cast<GtkWidget*>(ai_panel_tab_->web_view);
    if (!ai_panel_pop_) {
        ai_panel_pop_ = gtk_popover_new(anchor);
        GtkStyleContext* ctx = gtk_widget_get_style_context(ai_panel_pop_);
        gtk_style_context_add_class(ctx, "menu-popover");
        gtk_style_context_add_class(ctx, "ai-popover");
        gtk_popover_set_position(reinterpret_cast<GtkPopover*>(ai_panel_pop_), GTK_POS_BOTTOM);
        gtk_container_add(reinterpret_cast<GtkContainer*>(ai_panel_pop_), view);
        gtk_widget_show(view);
        horeyeus_signal_connect(ai_panel_pop_, "closed", reinterpret_cast<GCallback>(+[](GtkPopover*, gpointer d) {
            static_cast<BrowserApp*>(d)->ai_panel_closed_us_ = g_get_monotonic_time();
        }), this);
    } else {
        gtk_popover_set_relative_to(reinterpret_cast<GtkPopover*>(ai_panel_pop_), anchor);
    }
    int toolbar_bottom = 0;
    gint bx = 0, by = 0;
    if (gtk_widget_translate_coordinates(anchor, window_, 0, gtk_widget_get_allocated_height(anchor), &bx, &by)) toolbar_bottom = by;
    const ai_panel::Size sz = ai_panel::clamp_size(config_.ui_scale, gtk_widget_get_allocated_width(window_),
                                                   gtk_widget_get_allocated_height(window_), toolbar_bottom);
    gtk_widget_set_size_request(view, sz.w, sz.h);
    ai_panel_closed_us_ = 0;
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(ai_panel_pop_));
    gtk_widget_grab_focus(view);
    push_ai_status(ai_panel_tab_.get(), true);  // the page shows the conversation as it is right now
}

void BrowserApp::apply_ai_settings() {
    if (ai_bridge_) ai_bridge_->apply();
}

void BrowserApp::push_ai_status(BrowserTab* tab, bool detailed) {
    if (!ai_bridge_ || !tab || !tab->web_view) return;
    const std::string js = ai_bridge_->status_js(detailed);
    webkit_web_view_evaluate_javascript(tab->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

// Messages from perow://ai/ only (checked by the caller: token + perow:// origin). All logic is in ai_bridge.hpp.
void BrowserApp::handle_ai_message(BrowserTab* sender, std::string msg) {
    if (!ai_bridge_ || !sender || !sender->web_view) { passkeys::secure_wipe(msg); return; }
    const std::string js = ai_bridge_->handle(std::move(msg));
    if (!js.empty()) webkit_web_view_evaluate_javascript(sender->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

void BrowserApp::on_passwords_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_password_menu();
}

// The toolbar key button of the built-in "Password Manager" extension.
void BrowserApp::open_password_menu() {
    if (!config_.password_manager_enabled || !vault_) return;
    struct PwAct { BrowserApp* app; std::function<void(BrowserApp*)> fn; };
    GtkWidget* menu = gtk_menu_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(menu), "tab-menu");
    auto item = [&](const std::string& label, bool enabled, std::function<void(BrowserApp*)> fn) {
        GtkWidget* mi = gtk_menu_item_new_with_label(label.c_str());
        g_signal_connect_data(mi, "activate", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer d) {
            auto* a = static_cast<PwAct*>(d);
            a->fn(a->app);
        }), new PwAct{this, std::move(fn)}, +[](gpointer d, void*) { delete static_cast<PwAct*>(d); }, 0);
        gtk_widget_set_sensitive(mi, enabled ? 1 : 0);
        gtk_menu_shell_append(reinterpret_cast<GtkMenuShell*>(menu), mi);
    };
    std::vector<VaultEntry> fills;
    if (current_tab_ && vault_->unlocked() && current_tab_->uri.rfind("https://", 0) == 0)
        fills = vault_->for_host(Vault::normalize_host(current_tab_->uri));
    if (fills.size() < 2) {
        item("Fill password on this page", true, [](BrowserApp* app) { app->fill_password(""); });
    } else {
        for (const auto& e : fills)
            item("Fill password: " + (e.username.empty() ? std::string("(no username)") : passkeys::sanitize_display_text(e.username, 40)),
                 true, [id = e.id](BrowserApp* app) { app->fill_password(id); });
    }
    Vault::wipe(fills);
    item("Open passwords", true, [](BrowserApp* app) { app->open_tab("perow://passwords/", true); });
    item("Lock", vault_->unlocked(), [](BrowserApp* app) { app->handle_vault_message("vault_lock:"); });
    gtk_widget_show_all(menu);
    gtk_menu_attach_to_widget(reinterpret_cast<GtkMenu*>(menu), passwords_btn_, nullptr);
    // [fix3] 1: no trigger event is passed (the button's "clicked" may come from the keyboard): pop up under the button.
    gtk_menu_popup_at_widget(reinterpret_cast<GtkMenu*>(menu), passwords_btn_, 7, 1, nullptr);
}

void BrowserApp::toggle_password_manager() {
    config_.password_manager_enabled = !config_.password_manager_enabled;
    config_.save();
    if (vault_) vault_->set_enabled(config_.password_manager_enabled);  // off also locks
    rebuild_user_scripts();  // the sign-up password button comes and goes with the manager (applies to pages loaded from now on)
    if (passwords_btn_) {
        if (config_.password_manager_enabled) gtk_widget_show(passwords_btn_);
        else gtk_widget_hide(passwords_btn_);
        apply_beta_layout();
    }
    show_status_toast(config_.password_manager_enabled ? "PASSWORD MANAGER ON" : "PASSWORD MANAGER OFF", 4000);
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://passwords", 0) == 0) load_uri_in_tab(t.get(), "perow://passwords/");
        else if (t->uri.rfind("perow://extensions", 0) == 0 || t->uri.rfind("perow://settings", 0) == 0)
            load_uri_in_tab(t.get(), "perow://extensions/");
    }
}

// Actions of perow://passwords. The caller has already checked the bridge token and source page.
void BrowserApp::handle_vault_message(const std::string& msg) {
    if (!vault_ || msg.size() > 16 * 1024) return;
    if (!config_.password_manager_enabled) {
        show_status_toast("Password Manager is turned off.", 4000);
        return;
    }
    const size_t colon = msg.find(':');
    if (colon == std::string::npos) return;
    const std::string action = msg.substr(0, colon);
    std::vector<std::string> args;
    for (size_t start = colon + 1; args.size() < 4;) {
        const size_t amp = msg.find('&', start);
        args.push_back(page_actions::url_decode(msg.substr(start, amp == std::string::npos ? amp : amp - start)));
        if (amp == std::string::npos) break;
        start = amp + 1;
    }
    args.resize(4);
    std::string err, done;
    if (action == "vault_create") { err = vault_->create(args[0]); done = "PASSWORD VAULT CREATED"; }
    else if (action == "vault_unlock") { err = vault_->unlock(args[0]); done = "PASSWORDS UNLOCKED"; }
    else if (action == "vault_lock") { vault_->lock(); done = "PASSWORDS LOCKED"; }
    else if (action == "vault_add") { err = vault_->add(args[0], args[1], args[2]); done = "PASSWORD SAVED"; }
    else if (action == "vault_update") { err = vault_->update(args[0], args[1], args[2], args[3]); done = "PASSWORD UPDATED"; }
    else if (action == "vault_delete") { err = vault_->remove(args[0]); done = "PASSWORD DELETED"; }
    else return;
    for (auto& a : args) Vault::wipe(a);
    show_status_toast(err.empty() ? done : err, 4000);
    for (const auto& t : tabs_)
        if (t->uri.rfind("perow://passwords", 0) == 0) load_uri_in_tab(t.get(), "perow://passwords/");
}

// The result of the last import run, kept until the import page is built once more (it then shows it as its status line).
static std::string& pending_import_status() {
    static std::string text;
    return text;
}

// Actions of perow://import. The caller has already checked the bridge token and source page.
void BrowserApp::handle_import_message(const std::string& msg) {
    if (msg.size() > 24 * 1024 * 1024) return;
    const size_t colon = msg.find(':');
    if (colon == std::string::npos) return;
    const std::string action = msg.substr(0, colon);
    const std::string payload = msg.substr(colon + 1);
    data_import::ImportResult res;

    if (action == "import_run") {
        const size_t amp = payload.find('&');
        if (amp == std::string::npos) return;
        const int index = std::atoi(payload.substr(0, amp).c_str());
        const std::string flags = payload.substr(amp + 1);
        std::vector<data_import::SourceProfile> profiles = data_import::detect_profiles();
        if (index < 0 || index >= static_cast<int>(profiles.size())) {
            show_status_toast("That browser profile is no longer available.", 4000);
            return;
        }
        res = data_import::apply_import(profiles[index], flags.find('b') != std::string::npos,
                                        flags.find('h') != std::string::npos,
                                        flags.find('p') != std::string::npos, bookmarks_, privacy_,
                                        vault_.get());
    } else if (action == "import_csv") {
        res = data_import::apply_passwords_csv(page_actions::url_decode(payload), vault_.get());
    } else {
        return;
    }

    const std::string toast = data_import::summarize(res);
    pending_import_status() = toast;  // shown once on the import page after the reload below
    show_status_toast(toast, 7000);
    // Reload any open import/home/history/bookmarks tabs so they show the new data.
    for (const auto& t : tabs_) {
        for (const char* p : {"perow://import", "perow://home", "perow://history", "perow://bookmarks"}) {
            if (t->uri.rfind(p, 0) == 0) { load_uri_in_tab(t.get(), t->uri); break; }
        }
    }
}

// ==================== SECURITY BADGE AND NAVIGATION ====================
void BrowserApp::update_security_badge() {
    if (!sec_badge_ || !current_tab_) return;
    GtkStyleContext* sc = gtk_widget_get_style_context(sec_badge_);
    gtk_style_context_remove_class(sc, "sec-https");
    gtk_style_context_remove_class(sc, "sec-local");
    gtk_style_context_remove_class(sc, "sec-http");
    const std::string u = is_go_url(current_tab_->uri) ? go_target_url(current_tab_->uri) : current_tab_->uri;
    // "pw-error-page" == 2: the view shows the built-in load-error page (set in on_load_failed/on_load_changed).
    const bool load_failed = current_tab_->web_view &&
        reinterpret_cast<intptr_t>(g_object_get_data(current_tab_->web_view, "pw-error-page")) == 2;
    switch (addrbar::security_state(is_goudp_url(u) ? std::string("goudp://") : u, load_failed)) {
        case addrbar::Security::Driftline:
            gtk_label_set_text(reinterpret_cast<GtkLabel*>(sec_badge_), "Driftline");
            gtk_style_context_add_class(sc, "sec-https");
            break;
        case addrbar::Security::Secure:
            gtk_label_set_text(reinterpret_cast<GtkLabel*>(sec_badge_), "Secure");
            gtk_style_context_add_class(sc, "sec-https");
            break;
        case addrbar::Security::Local:
            gtk_label_set_text(reinterpret_cast<GtkLabel*>(sec_badge_), "Local");
            gtk_style_context_add_class(sc, "sec-local");
            break;
        case addrbar::Security::NotSecure:
            gtk_label_set_text(reinterpret_cast<GtkLabel*>(sec_badge_), "Not secure");
            gtk_style_context_add_class(sc, "sec-http");
            break;
    }
}

void BrowserApp::load_uri_in_tab(BrowserTab* tab, const std::string& raw_url) {
    if (!tab || !tab->web_view) return;
    if (is_html_fullscreen_ && tab->web_view == fullscreen_view_) leave_media_fullscreen(false);
    std::string uri = raw_url == "perow://tor-blocked/" ? raw_url : normalize_user_input(raw_url, config_);
    {
        // The store and forum are built in: their old web addresses open the built-in pages.
        const std::string origin = account_.api_origin.empty() ? "https://horeyeus.com" : account_.api_origin;
        for (const auto& [web, local] : {std::pair<std::string, std::string>{origin + "/extensions", "perow://market/"},
                                          {origin + "/forum", "perow://forum/"}}) {
            if (uri == web || uri.rfind(web + "/", 0) == 0 || uri.rfind(web + "?", 0) == 0 || uri.rfind(web + "#", 0) == 0 ||
                uri.rfind(web + ".html", 0) == 0)
                uri = local;
        }
    }
    if ((tab->tor_enabled || config_.tor_whole_browser) && uri.rfind("perow://", 0) != 0 && !tab->pending_tor_url.empty()) {
        tab->pending_tor_url = uri; uri = "perow://tor-blocked/";
    }
    tab->uri = uri;
    {
        // An https address the browser chose itself (the user typed no scheme): remembered once, so a refused or
        // timed-out connection can offer the plain http address instead (never for a typed https:// or a link).
        const size_t sch = raw_url.find("://");
        const bool typed_scheme = sch != std::string::npos && raw_url.find_first_of("/?# ") > sch;
        const bool chosen = uri.rfind("https://", 0) == 0 && !typed_scheme && raw_url.rfind("go://", 0) != 0;
        auto* mark = new std::string(chosen ? uri : std::string());
        g_object_set_data_full(tab->web_view, "pw-https-chosen", mark, +[](gpointer p) { delete static_cast<std::string*>(p); });
    }
    apply_js_policy_for_tab(tab);
    apply_site_view_settings(tab->web_view, uri, tab->isolated, tab->tor_enabled || config_.tor_whole_browser, build_user_agent(), config_.allow_popups);
    if (tab->udp) {
        go_udp_stop(tab->udp, tab->tor_enabled || config_.tor_whole_browser);
        tab->udp.reset();
        webkit_user_content_manager_unregister_script_message_handler(tab->content_manager, "horeyeusgoudp");
        set_link_hints(tab->web_view, true);
        set_media_stream(tab->web_view, false);
        rebuild_user_scripts();
    }
    if (is_goudp_url(uri)) {
        const bool tor = tab->tor_enabled || config_.tor_whole_browser;
        if (!tor) {
            tab->udp = std::make_shared<GoUdpSession>();
            tab->udp->view = tab->web_view;
            webkit_user_content_manager_remove_all_scripts(tab->content_manager);
            set_link_hints(tab->web_view, false);
            webkit_user_content_manager_register_script_message_handler(tab->content_manager, "horeyeusgoudp");
            set_media_stream(tab->web_view, true);  // calls; every use still asks the user
        }
        webkit_web_view_load_alternate_html(tab->web_view, (tor ? go_udp_blocked_html() : go_udp_shell_html()).c_str(),
                                            uri.c_str(), "about:blank");
    } else if (is_go_url(uri)) {
        // Alternate HTML skips decide-policy, so this cannot loop back into the go:// branch there.
        webkit_web_view_load_alternate_html(tab->web_view, go_shell_html().c_str(), uri.c_str(),
                                            go_target_url(uri).c_str());
    } else {
        webkit_web_view_load_uri(tab->web_view, uri.c_str());
    }
    if (tab == current_tab_) {
        gtk_entry_set_text(reinterpret_cast<GtkEntry*>(url_entry_), tab->uri.c_str());
        update_security_badge();
        update_bookmark_button();
    }
}

void BrowserApp::navigate_active(const std::string& raw_input) {
    if (!current_tab_) { open_tab(raw_input, true); return; }
    load_uri_in_tab(current_tab_, raw_input);
    if (current_tab_->web_view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
}

// ==================== PER-SITE TAB MODES (typed links only) ====================

bool BrowserApp::host_in_history(const std::string& host) {
    return port::host_in_history(host, privacy_.history());
}

// Address-bar entry: a site's saved mode (isolated / Tor / standard) decides how it opens. Sites never
// visited before and without a rule show the site-mode bar first, so a Tor choice never leaks a
// clearnet request. The + button, Ctrl+T, links, history and bookmarks never ask.
void BrowserApp::navigate_typed(const std::string& raw_input) {
    // Search keywords ("w rust lang"): expanded before the usual address and search rules.
    if (g_sugg.intranet_bar_shown) { ask_bar_hide(); g_sugg.intranet_bar_shown = false; }  // [sugg] B83: a new address ends the old question
    const std::optional<std::string> keyword_url = expand_keyword(parse_keywords(config_.search_keywords), raw_input);
    // [sugg] A97: a bookmark keyword ("wiki rust") counts only on an exact first-word match and after the search keywords.
    const std::optional<std::string> bookmark_url = keyword_url ? std::nullopt : bookmarks_.expand_keyword(raw_input);
    const std::string url = keyword_url ? *keyword_url : bookmark_url ? normalize_user_input(*bookmark_url, config_) : normalize_user_input(raw_input, config_);
    if (!keyword_url && !bookmark_url) {  // [sugg] B86: what was typed, for the error page's search link
        g_sugg.last_raw = raw_input.substr(0, 400);
        g_sugg.last_url = url;
        g_sugg.last_at = static_cast<long long>(std::time(nullptr));
    }
    const std::string host = site_modes::host_of_url(url);
    // The project's own site (account, forum, extensions market) shares the account session with the browser. In an
    // isolated or Tor tab that session is not there, so sign-in and the browser-only pages fail: a site rule or the
    // "how to open" question never applies to it.
    const std::string own_host = site_modes::host_of_url(account_.api_origin.empty() ? "https://horeyeus.com" : account_.api_origin);
    const bool own_site = !host.empty() && !own_host.empty() && site_modes::base_domain(host) == site_modes::base_domain(own_host);
    if (!host.empty() && !own_site && current_tab_ && !config_.tor_whole_browser) {
        const std::string mode = site_rules_.mode_for(host);
        if (mode.empty() && site_rules_.ask && !host_in_history(host)) { show_site_mode_bar(url, host); return; }
        if (!mode.empty() && !apply_site_mode_to_tab(current_tab_, mode, url)) return;
        if (mode == "iso" || mode == "tor") return;  // the rebuilt tab already loads the URL
    }
    navigate_active(url);
    if (!keyword_url && !bookmark_url) sugg_offer_intranet(raw_input, url);  // [sugg] B83
}

// [sugg] B63: the open tab a "Switch to tab" row stands for: not the current tab, never a Tor or isolated one.
BrowserTab* BrowserApp::sugg_switch_target(const std::string& url) {
    if (config_.tor_whole_browser) return nullptr;
    for (const auto& t : tabs_) {
        if (t.get() == current_tab_ || t->tor_enabled || t->isolated || t->uri.empty()) continue;
        if (mark_open_tabs({url}, {t->uri})[0]) return t.get();
    }
    return nullptr;
}

// [sugg] A35: "Paste and go": the clipboard text, cleaned (joined broken URL, first URL of a longer text), opened as if typed.
void BrowserApp::sugg_paste_and_go() {
    GtkClipboard* cb = gtk_clipboard_get(gdk_atom_intern("CLIPBOARD", 0));
    if (!cb) return;
    struct Ctx { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; };
    gtk_clipboard_request_text(cb, +[](GtkClipboard*, const gchar* text, gpointer d) {
        std::unique_ptr<Ctx> c(static_cast<Ctx*>(d));
        if (!c->alive || !c->alive->load()) return;
        std::string raw = text ? text : "";
        if (raw.size() > 20000) {
            size_t cut = 20000;
            while (cut > 0 && (static_cast<unsigned char>(raw[cut]) & 0xC0) == 0x80) --cut;
            raw.resize(cut);
        }
        const std::string clean = clean_pasted_input(raw);
        if (clean.empty()) { c->app->show_status_toast("Nothing to paste and go: the clipboard has no text."); return; }
        c->app->url_suggest_hide();
        c->app->url_suggest_quiet_ = true;
        gtk_entry_set_text(reinterpret_cast<GtkEntry*>(c->app->url_entry_), clean.c_str());
        c->app->url_suggest_quiet_ = false;
        c->app->navigate_typed(clean);
    }, new Ctx{this, app_alive_flag()});
}

// [sugg] B83: after ONE plain word went to the search engine, ask whether a machine of that name on the local network was meant.
// It only asks; nothing is opened until the button is pressed.
void BrowserApp::sugg_offer_intranet(const std::string& raw_input, const std::string& url) {
    if (!current_tab_ || current_tab_->tor_enabled || config_.tor_whole_browser) return;
    const auto cand = sugg_intranet_offer(raw_input, url, config_.search_url_for(url_encode(sugg_trim(raw_input))));
    if (!cand) return;
    g_sugg.intranet_bar_shown = true;
    ask_bar_show(root_box_, site_bar_, "Did you mean " + *cand + " ?", "Open", [this, target = cand->substr(7)]() { navigate_typed(target); });  // "router/" is the typed form of http://router/ (a bare http://router/ would be searched)
}

bool BrowserApp::apply_site_mode_to_tab(BrowserTab* tab, const std::string& mode, const std::string& url) {
    if (!tab) return false;
    if (mode == "iso") {
        tab->uri = url;
        rebuild_tab_webview(tab, true, tab->tor_enabled);
    } else if (mode == "tor") {
        TorStatus st = tor_.ensure_tor_ready(config_.tor_socks_port);
        if (!st.running) {
            tab->pending_tor_url = url;
            tab->uri = "perow://tor-blocked/";
            rebuild_tab_webview(tab, true, true);
            show_status_toast(st.message, 9000);
            return false;
        }
        active_tor_proxy_uri_ = st.proxy_uri;
        tab->uri = url;
        rebuild_tab_webview(tab, true, true);
    } else {
        return true;  // standard: keep the tab as it is
    }
    update_tab_styles();
    update_tab_label(tab);
    update_privacy_control_buttons();
    return true;
}

void BrowserApp::show_site_mode_bar(const std::string& url, const std::string& host) {
    if (!site_bar_) { navigate_active(url); return; }
    site_bar_url_ = url;
    site_bar_host_ = host;
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(site_bar_lbl_),
                       ("How should " + host + " open?  1 Isolated   2 Tor   Enter Standard   Esc Cancel").c_str());
    gtk_toggle_button_set_active(reinterpret_cast<GtkToggleButton*>(site_bar_noask_), 0);
    gtk_widget_show_all(site_bar_);
}

void BrowserApp::answer_site_mode_bar(const std::string& mode) {
    if (!site_bar_ || !gtk_widget_is_visible(site_bar_)) return;
    gtk_widget_hide(site_bar_);
    const std::string url = site_bar_url_, host = site_bar_host_;
    site_bar_url_.clear();
    site_bar_host_.clear();
    if (mode == "cancel" || url.empty()) return;
    if (gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(site_bar_noask_))) site_rules_.ask = false;
    site_rules_.set(host, mode);
    site_rules_.save(UserConfig::data_root_dir());
    if (mode == "std") {
        show_status_toast(host + " saved as a standard site. Change site modes any time in Settings > Privacy & Site Data.", 7000);
    } else {
        show_status_toast(host + (mode == "tor" ? " will always open over Tor [TOR]." : " will always open isolated [ISO]."), 5000);
    }
    if (!site_rules_.ask) show_status_toast("Site-mode questions turned off. Turn them back on in Settings > Privacy & Site Data.", 7000);
    if (!current_tab_) { open_tab(url, true); return; }
    if (mode == "iso" || mode == "tor") { apply_site_mode_to_tab(current_tab_, mode, url); return; }
    navigate_active(url);
}

// ==================== FIND IN PAGE BAR (Ctrl+F) ====================

void BrowserApp::open_find_bar() {
    auto show = [this]() {
        gtk_widget_show_all(find_bar_);
        gtk_widget_grab_focus(find_entry_);
        gtk_editable_select_region(reinterpret_cast<GtkEditable*>(find_entry_), 0, -1);
    };
    if (!current_tab_ || !current_tab_->web_view || current_tab_->udp) return show();  // goudp:// apps get no page scripts
    // The words selected on the page become the search text. They are asked for before the field takes the focus: selecting
    // the old text in the field makes WebKit drop the page's selection. The answer arrives after the bar is open.
    BrowserTab* tab = current_tab_;
    WebKitWebView* view = tab->web_view;
    const gchar* shown = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(find_entry_));
    const std::string opened_with = shown ? shown : "";
    const unsigned searches = g_find.searches;
    eval_js_text(view, ui_fix4::selection_js(), [this, tab, view, opened_with, searches](WebKitWebView*, bool has, std::string raw) {
        const std::string seed = has ? find_seed::seed_from_selection(raw) : std::string();
        if (seed.empty() || current_tab_ != tab || tab->web_view != view || !gtk_widget_is_visible(find_bar_)) return;
        const gchar* now = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(find_entry_));
        if (searches != g_find.searches || !now || opened_with != now) return;  // typed or searched meanwhile: that stays
        // The selection is the match this open bar has just highlighted: nothing new to search for.
        if (view == g_find.last_view && find_seed::same_search(seed, g_find.last_text, g_find.opts.match_case)) return;
        g_find.seeding = true;
        gtk_entry_set_text(reinterpret_cast<GtkEntry*>(find_entry_), seed.c_str());
        g_find.seeding = false;
        g_find.from_selection = true;
        g_find.last_text.clear();  // a new search, also when the field already held these words
        find_in_page(seed, true, false);
        g_find.select_on_count = find_entry_;
        find_select_text(find_entry_);
    });
    show();
}

void BrowserApp::close_find_bar() {
    gtk_widget_hide(find_bar_);
    g_find.last_text.clear();
    g_find.current = g_find.total = 0;
    g_find.counted = false;
    find_ui_refresh();
    if (current_tab_ && current_tab_->web_view) {
        WebKitFindController* fc = webkit_web_view_get_find_controller(current_tab_->web_view);
        if (fc) webkit_find_controller_search_finish(fc);
        gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
    }
}

void BrowserApp::find_in_page(const std::string& text, bool next, bool prev) {
    if (!current_tab_ || !current_tab_->web_view) return;
    WebKitFindController* fc = webkit_web_view_get_find_controller(current_tab_->web_view);
    if (!fc) return;
    ensure_find_signals(fc);
    ++g_find.searches;
    g_find.select_on_count = nullptr;
    if (g_find.case_btn) g_find.opts.match_case = gtk_toggle_button_get_active(reinterpret_cast<GtkToggleButton*>(g_find.case_btn)) != 0;
    if (text.empty()) {
        webkit_find_controller_search_finish(fc);
        g_find.last_text.clear();
        g_find.current = g_find.total = 0;
        g_find.counted = false;
        find_ui_refresh();
        return;
    }
    const guint flags = webkit_find_flags(g_find.opts);
    const bool same = text == g_find.last_text && flags == g_find.last_flags && current_tab_->web_view == g_find.last_view;
    if (same && prev) {
        webkit_find_controller_search_previous(fc);
        g_find.current = find_step_index(g_find.current, g_find.total, false);
    } else if (same && next) {
        webkit_find_controller_search_next(fc);
        g_find.current = find_step_index(g_find.current, g_find.total, true);
    } else if (next || prev) {
        // A fresh "previous" (closed bar, other tab) searches backwards; next / previous set the direction themselves later.
        webkit_find_controller_search(fc, text.c_str(), prev ? flags | kFindBackwards : flags, 1000);
        g_find.last_text = text;
        g_find.last_flags = flags;
        g_find.last_view = current_tab_->web_view;
        g_find.current = prev ? static_cast<unsigned>(-1) : 1;  // -1: "found-text" clamps it to the last match
        g_find.total = 0;  // "found-text" fills it in
        g_find.counted = false;
    }
    find_ui_refresh();
}

// ==================== BOTTOM ':' COMMAND PROMPT ====================

void BrowserApp::open_command_prompt() {
    if(!config_.vim_mode_enabled)return;
    if (!config_.vim_mode_enabled) return;
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(cmd_entry_), "");
    gtk_widget_show_all(cmd_bar_);
    gtk_widget_grab_focus(cmd_entry_);
}

void BrowserApp::close_command_prompt() {
    gtk_widget_hide(cmd_bar_);
    if (current_tab_ && current_tab_->web_view) {
        gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));
    }
}

void BrowserApp::show_status_toast(const std::string& msg, int duration_ms) {
    if(!toast_bar_)return;
    gtk_label_set_text(reinterpret_cast<GtkLabel*>(toast_lbl_), msg.c_str());
    gtk_widget_show_all(toast_bar_);
    if (auto* act_btn = static_cast<GtkWidget*>(g_object_get_data(reinterpret_cast<gpointer>(toast_bar_), "data-act-btn")))
        gtk_widget_hide(act_btn);  // [data] B94: a plain toast has no action
    if (toast_source_id_) g_source_remove(toast_source_id_);
    toast_source_id_ = g_timeout_add(static_cast<guint>(std::max(1, duration_ms)), +[](gpointer d) -> gboolean {
        auto* app = static_cast<BrowserApp*>(d); app->toast_source_id_ = 0;
        if (app->toast_bar_) gtk_widget_hide(app->toast_bar_);
        return 0;
    }, this);
}

// [data] B94: toast with an action button. The button is created once inside the existing toast bar (default button
// look, not shown by show_all) and holds a heap copy of the callback; clicking it hides the toast and runs the callback.
void BrowserApp::show_status_toast_action(const std::string& msg, const std::string& action_label, std::function<void()> action, int duration_ms) {
    if (!toast_bar_ || !action) { show_status_toast(msg, duration_ms); return; }
    GtkWidget* btn = static_cast<GtkWidget*>(g_object_get_data(reinterpret_cast<gpointer>(toast_bar_), "data-act-btn"));
    if (!btn) {
        btn = gtk_button_new_with_label(action_label.c_str());
        gtk_widget_set_no_show_all(btn, 1);
        gtk_box_pack_end(reinterpret_cast<GtkBox*>(toast_bar_), btn, 0, 0, 0);
        g_object_set_data(reinterpret_cast<gpointer>(toast_bar_), "data-act-btn", btn);
        horeyeus_signal_connect(btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton* b, gpointer d) {
            auto* app = static_cast<BrowserApp*>(d);
            auto* fn = static_cast<std::function<void()>*>(g_object_get_data(reinterpret_cast<gpointer>(b), "data-act-fn"));
            std::function<void()> run;
            if (fn) run = *fn;
            g_object_set_data(reinterpret_cast<gpointer>(b), "data-act-fn", nullptr);
            gtk_widget_hide(reinterpret_cast<GtkWidget*>(b));
            if (app->toast_bar_) gtk_widget_hide(app->toast_bar_);
            if (run && app_alive_flag() && app_alive_flag()->load()) run();
        }), this);
    }
    gtk_button_set_label(reinterpret_cast<GtkButton*>(btn), action_label.c_str());
    g_object_set_data_full(reinterpret_cast<gpointer>(btn), "data-act-fn", new std::function<void()>(std::move(action)),
                           +[](gpointer p) { delete static_cast<std::function<void()>*>(p); });
    show_status_toast(msg, duration_ms);
    gtk_widget_show(btn);
}

void BrowserApp::execute_command(const std::string& raw_cmd) {
    std::string cmd = trim_ws(raw_cmd);
    if (!cmd.empty() && cmd[0] == ':') cmd = trim_ws(cmd.substr(1));
    close_command_prompt();
    if (cmd.empty()) return;
    if (cmd == "devtools") { if(current_tab_) webkit_web_inspector_show(webkit_web_view_get_inspector(current_tab_->web_view)); return; }
    if (cmd == "cleantrack") {config_.strip_tracking_params=!config_.strip_tracking_params;config_.save();show_status_toast(config_.strip_tracking_params?"TRACKING URL CLEANER ON":"TRACKING URL CLEANER OFF");return;}

    std::string verb, arg;
    size_t sp = cmd.find(' ');
    if (sp == std::string::npos) verb = cmd;
    else { verb = cmd.substr(0, sp); arg = trim_ws(cmd.substr(sp + 1)); }
    for (char& c : verb) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (verb == "s" || verb == "save") {
        privacy_.save_all_browsing_data(all_open_urls(), [this](const std::string& status) {
            update_privacy_badge();
            if (gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
            show_status_toast(status, 8500);
        });
    } else if (verb == "rt" || verb == "rmtrackers") {
        privacy_.remove_trackers(all_web_views(), [this](const std::string& status) {
            update_privacy_badge();
            if (gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
            show_status_toast(status, 8500);
        });
    } else if (verb == "rc" || verb == "rmcookies") {
        privacy_.remove_all_cookies(all_web_views(), [this](const std::string& status) {
            update_privacy_badge();
            if (gtk_widget_is_visible(privacy_panel_)) render_privacy_panel();
            show_status_toast(status, 8500);
        });
    } else if (verb == "isolate" || verb == "iso") {
        if (arg == "tab") toggle_active_tab_isolation();
        else toggle_tab_isolation_mode();
    } else if (verb == "tiso" || verb == "isotab") {
        open_tab(arg.empty() ? "perow://home/" : arg, true, true, false);
        show_status_toast("OPENED NEW ISOLATED TAB [ISO]");
    } else if (verb == "tor") {
        if (arg == "tab") toggle_active_tab_tor();
        else toggle_tor_whole_browser();
    } else if (verb == "tortab" || verb == "ttor") {
        if (!arg.empty()) {
            open_tab(arg, true, true, true);
            show_status_toast("OPENED NEW TOR TAB [TOR]: " + arg);
        } else {
            toggle_active_tab_tor();
        }
    } else if (verb == "torport" && !arg.empty()) {
        try {
            int p = std::stoi(arg);
            if (p > 0 && p <= 65535) {
                config_.tor_socks_port = p;
                config_.save();
                show_status_toast("TOR PORT SAVED; disable/re-enable Tor to apply -> " + std::to_string(p));
            }
        } catch (...) {}
    } else if (verb == "js" || verb == "jsblock" || verb == "noscript") {
        toggle_js_blocker();
    } else if (verb == "scale") {
        if (arg.empty() || arg == "reset") {
            set_window_scale(1.0, true);
        } else {
            try {
                double val = std::stod(arg);
                if (val > 3.0) val /= 100.0; // allow :scale 125 or :scale 1.25
                set_window_scale(val, true);
            } catch (...) {}
        }
    } else if (verb == "b" || verb == "bm") {
        toggle_bookmark_current_page();
    } else if (verb == "bms" || verb == "bookmarks") {
        open_tab("perow://bookmarks/", true);
    } else if (verb == "theme") {
        if (!arg.empty()) set_theme(arg);
        else cycle_theme();
    } else if (verb == "engine" && !arg.empty()) {
        if (!is_known_engine(arg)) {
            show_status_toast("Unknown search engine \"" + arg + "\". Known engines: " + known_engines_hint(), 6000);
        } else {
            std::string eng = arg;
            for (auto& ch : eng) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            config_.search_engine = eng;
            config_.save();
            show_status_toast("SEARCH ENGINE -> " + eng);
        }
    } else if (verb == "find" && !arg.empty()) {
        open_find_bar();
        gtk_entry_set_text(reinterpret_cast<GtkEntry*>(find_entry_), arg.c_str());
        find_in_page(arg, true, false);
    } else if (verb == "zoom" && !arg.empty()) {
        try {
            double pct = std::stod(arg);
            if (current_tab_ && current_tab_->web_view) {
                current_tab_->zoom_level = std::clamp(pct / 100.0, 0.5, 2.5);
                webkit_web_view_set_zoom_level(current_tab_->web_view, std::clamp(current_tab_->zoom_level * config_.ui_scale, 0.5, 3.0));
                show_status_toast("ZOOM -> " + std::to_string(static_cast<int>(pct)) + "%");
                keys_zoom_chip_set(current_tab_->zoom_level, config_.default_zoom);  // [keys] B60
            }
        } catch (...) {}
    } else if (verb == "c" || verb == "clearcache") {
        privacy_.purge_cache_now();
        show_status_toast("CACHE PURGED NOW (all cache also auto-deletes on close).");
    } else if (verb == "home") {
        navigate_active("perow://home/");
    } else if ((verb == "o" || verb == "open") && !arg.empty()) {
        navigate_active(arg);
    } else if (verb == "t" || verb == "tabnew") {
        open_tab(arg.empty() ? "perow://home/" : arg, true);
    } else if (verb == "u" || verb == "undo") {
        reopen_closed_tab();
    } else if (verb == "shield" || verb == "privacy") {
        toggle_privacy_panel();
    } else if (verb == "settings" || verb == "config" || verb == "prefs") {
        open_settings(arg.empty() ? "general" : arg);
    } else if (verb == "ext" || verb == "extensions") {
        open_settings("extensions");
    } else if (verb == "notes" || verb == "mindmap") {
        open_tab("perow://notes/", true);
    } else if (verb == "store" || verb == "extstore") {
        open_tab("perow://market/", true);
    } else if (verb == "forum") {
        open_tab("perow://forum/", true);
    } else if (verb == "split") {
        toggle_split_screen(arg);
    } else if (verb == "unsplit") {
        close_split_screen();
    } else if (verb == "popups") {
        config_.allow_popups = (arg == "on" || arg == "1" || (arg.empty() && !config_.allow_popups));
        config_.save();
        sync_popup_setting_to_webviews();
        show_status_toast(std::string("POP-UP WINDOWS -> ") + (config_.allow_popups ? "ALLOWED" : "BLOCKED"));
    } else if (verb == "exportcfg") {
        show_status_toast("EXPORTED CONFIG -> " + config_.export_config_to_file());
    } else if (verb == "fs" || verb == "fullscreen") {
        toggle_browser_fullscreen();
    } else if (verb == "autofs") {
        config_.auto_fullscreen_videos = (arg == "on" || arg == "1" || (arg.empty() && !config_.auto_fullscreen_videos));
        config_.save();
        rebuild_user_scripts();
        sync_media_settings_to_webviews();
        show_status_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ") + (config_.auto_fullscreen_videos ? "ON" : "OFF"));
    } else if (verb == "smoothmedia" || verb == "smooth") {
        config_.smooth_media_playback = (arg == "on" || arg == "1" || (arg.empty() && !config_.smooth_media_playback));
        config_.save();
        rebuild_user_scripts();
        sync_media_settings_to_webviews();
        show_status_toast(std::string("SMOOTH MEDIA PLAYBACK -> ") + (config_.smooth_media_playback ? "ON (GPU video & MSE enabled)" : "OFF"));
    } else if (verb == "downloads" || verb == "dl") {
        open_downloads_page();
    } else if (verb == "history") {
        open_history_page();
    } else if (verb == "account") {
        open_account_page();
    } else if (verb == "share") {
        share_current_url();
    } else if (verb == "savesite") {
        toggle_save_current_site();
    } else if (verb == "mute") {
        toggle_mute_current_tab();
    } else if (verb == "dup" || verb == "duplicate") {
        duplicate_current_tab();
    } else if (verb == "reader") {
        toggle_reader_mode();
    } else if (verb == "print") {
        print_current_page();
    } else if (verb == "updates" || verb == "update") {
        check_for_updates_now();
    } else if (verb == "q" || verb == "quit" || verb == "exit") {
        if (may_stop_downloads()) gtk_widget_destroy(window_);
    } else if (verb == "help" || verb == "?") {
        show_status_toast(":fs | :autofs | :smoothmedia | :settings | :ext | :split | :popups | :isolate | :tiso | :tor | :tortab | :js | :scale | :s | :rt | :rc | :c | :theme | :q", 12000);
    } else {
        show_status_toast("UNKNOWN COMMAND ':" + cmd + "' — try :help");
    }
}

void BrowserApp::update_privacy_badge() {
    privacy_.refresh_cookie_count([this](size_t ck_count) {
        const auto& st = privacy_.stats();
        // Shield icon + a small pill with the tracker count; the tooltip keeps the full numbers.
        std::ostringstream ss;
        ss << "Privacy shield: trackers " << st.observed_trackers << ", cookies " << ck_count
           << (st.tracker_blocking_active ? ", blocking on" : "");
        gtk_widget_set_tooltip_text(privacy_btn_, ss.str().c_str());
        if (auto* badge = static_cast<GtkWidget*>(g_object_get_data(privacy_btn_, "badge"))) {
            gtk_label_set_text(reinterpret_cast<GtkLabel*>(badge), std::to_string(st.observed_trackers).c_str());
            if (st.observed_trackers > 0) gtk_widget_show(badge);
            else gtk_widget_hide(badge);
        }
    });
}

// ==================== BOOKMARKS ====================

void BrowserApp::toggle_bookmark_current_page() {
    if (bookmark_pop::close_open(window_)) return;  // a second press on the star or Ctrl+D closes the window
    if (!current_tab_ || current_tab_->uri.empty()) return;
    const std::string uri = current_tab_->uri;
    if (uri.rfind("perow://bookmarks", 0) == 0) return;
    // An address that only differs by http/https, www., a trailing slash or a #fragment counts as the same bookmark.
    const PageBookmark* equiv = bookmarks_.find_equivalent(uri);
    const bool added = !equiv;
    if (added) {
        bookmarks_.add_or_update_page(uri, current_tab_->title);
        save_bookmark_icon(current_tab_);  // the tab already has the site's icon
        bookmarks_changed();
        fetch_missing_bookmark_icons();    // when it has none yet (page still loading, or a link opened from elsewhere)
        equiv = bookmarks_.find_equivalent(uri);
        if (!equiv) return;
    }
    const PageBookmark saved = *equiv;  // a copy: the edits below change the list
    GtkWidget* anchor = bookmark_btn_ && gtk_widget_is_visible(bookmark_btn_) ? bookmark_btn_
                        : menu_btn_ && gtk_widget_is_visible(menu_btn_)       ? menu_btn_
                                                                              : nullptr;
    if (!anchor) {  // full screen: no toolbar to open a window at
        show_status_toast((added ? "Bookmarked: " : "Already bookmarked: ") + bookmark_edit::message_name(saved.title, saved.url));
        return;
    }
    // The window gives the focus back to where it was: that shall be the page.
    if (current_tab_->web_view) gtk_widget_grab_focus(reinterpret_cast<GtkWidget*>(current_tab_->web_view));

    // Everything below belongs to the bookmark that was opened, whatever the tabs do meanwhile.
    const auto refresh = [this]() {
        bookmarks_changed();
        for (const auto& t : tabs_) if (t->web_view && t->uri.rfind("perow://bookmarks", 0) == 0) load_uri_in_tab(t.get(), "perow://bookmarks/");
    };
    const auto write = [this, refresh, added, url = saved.url, folder = saved.folder](const bookmark_pop::Entered& in, bool closing) {
        if (!app_alive_flag() || !app_alive_flag()->load() || !bookmarks_.is_bookmarked(url)) return bookmark_edit::Result::Gone;
        const bookmark_edit::Edit edit{url, in.name, in.folder};
        const bookmark_edit::Result r = closing ? bookmark_edit::apply_closing(bookmarks_, edit) : bookmark_edit::apply(bookmarks_, edit);
        std::string chosen;
        if (r != bookmark_edit::Result::BadFolder && in.chosen && (added || in.folder != folder) &&
            BookmarkManager::normalize_folder_name(in.folder, chosen)) bm_last_folder_ = chosen;
        if (r == bookmark_edit::Result::Saved) refresh();
        return r;
    };
    bookmark_pop::Callbacks cb;
    cb.done = [write](const bookmark_pop::Entered& in) { return write(in, false); };
    cb.closed = [write](const bookmark_pop::Entered& in) { write(in, true); };
    cb.remove = [this, refresh, url = saved.url]() {  // runs from an idle callback
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        const PageBookmark* now = bookmarks_.find_equivalent(url);
        if (!now || now->url != url) return;
        const std::string name = bookmark_edit::message_name(now->title, url);
        bookmarks_.remove_page(url);
        forget_bookmark_icon(url);
        refresh();
        show_status_toast_action("Removed bookmark: " + name, "Undo", [this]() { undo_bookmark_removal(); });  // [data] B94
    };
    bookmark_pop::Spec spec;
    spec.just_added = added;
    spec.name = saved.title;
    spec.folder = saved.folder;
    spec.folders = bookmarks_.folders();
    spec.last_folder = bm_last_folder_;
    spec.width = static_cast<int>(std::lround(320 * std::clamp(config_.ui_scale, 0.75, 2.0)));
    bookmark_pop::open(window_, anchor, spec, std::move(cb));
}

// [data] B94: the "Undo" action of the bookmark-removed toast.
void BrowserApp::undo_bookmark_removal() {
    if (!bookmarks_.restore_last_removed()) {
        show_status_toast("NOTHING TO RESTORE", 4000);
        return;
    }
    bookmarks_changed();
    for (const auto& t : tabs_) if (t->web_view && t->uri.rfind("perow://bookmarks", 0) == 0) load_uri_in_tab(t.get(), "perow://bookmarks/");
    show_status_toast("BOOKMARK RESTORED", 4000);
}

void BrowserApp::update_bookmark_button() {
    if (!bookmark_btn_) return;
    GtkStyleContext* sc = gtk_widget_get_style_context(bookmark_btn_);
    if (current_tab_ && bookmarks_.find_equivalent(current_tab_->uri)) {
        gtk_icons::set(static_cast<GtkWidget*>(g_object_get_data(bookmark_btn_, "icon")), "bookmark", true);
        gtk_style_context_add_class(sc, "bm-on");
    } else {
        gtk_icons::set(static_cast<GtkWidget*>(g_object_get_data(bookmark_btn_, "icon")), "bookmark", false);
        gtk_style_context_remove_class(sc, "bm-on");
    }
}

void BrowserApp::export_bookmarks() {
    const std::string path = port::export_bookmarks_file(bookmarks_);
    show_status_toast(path.empty() ? "Bookmark export failed" : "EXPORTED BOOKMARKS -> " + path);
}

// ==================== BOOKMARK ICONS ====================
std::set<std::string> BrowserApp::bookmark_icon_hosts() const {
    std::set<std::string> out;
    const std::string root = bookmark_icon_root();
    for (const auto& b : bookmarks_.page_bookmarks()) {
        const std::string host = favicon_cache::host_of(b.url);
        if (!host.empty() && favicon_cache::has(root, host)) out.insert(host);
    }
    return out;
}

// Privacy: an icon is stored only for a normal tab (not Tor, not isolated) on a site that has a bookmark, never for
// plain history. The write is skipped while the saved file is younger than a week.
void BrowserApp::save_bookmark_icon(BrowserTab* tab) {
    if (!tab || !tab->web_view || tab->tor_enabled || tab->isolated || tab->udp || config_.tor_whole_browser) return;
    const std::string host = favicon_cache::host_of(tab->uri);
    if (host.empty()) return;
    bool bookmarked = false;
    for (const auto& b : bookmarks_.page_bookmarks())
        if (favicon_cache::host_of(b.url) == host) { bookmarked = true; break; }
    if (!bookmarked) return;
    const std::string root = bookmark_icon_root();
    if (favicon_cache::fresh(root, host)) return;
    // While a page loads WebKit may still hold the icon of the page before it; the next call (load finished or a
    // new icon) saves the right one.
    if (webkit_web_view_is_loading(tab->web_view)) return;
    cairo_surface_t* src = webkit_web_view_get_favicon(tab->web_view);  // borrowed: never destroy
    const int w = src ? cairo_image_surface_get_width(src) : 0, h = src ? cairo_image_surface_get_height(src) : 0;
    if (w <= 0 || h <= 0) return;
    std::error_code ec;
    fs::create_directories(favicon_cache::dir_of(root), ec);
    const std::string tmp = favicon_cache::temp_path_for(root, host).string();
    constexpr int kMaxSide = 128;  // an icon, not a picture: bigger ones are scaled down
    int status;
    if (std::max(w, h) > kMaxSide) {
        const double k = static_cast<double>(kMaxSide) / std::max(w, h);
        const int nw = std::max(1, static_cast<int>(std::lround(w * k))), nh = std::max(1, static_cast<int>(std::lround(h * k)));
        cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, nw, nh);
        cairo_t* cr = cairo_create(out);
        cairo_scale(cr, static_cast<double>(nw) / w, static_cast<double>(nh) / h);
        cairo_set_source_surface(cr, src, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_destroy(cr);
        status = cairo_surface_write_to_png(out, tmp.c_str());
        cairo_surface_destroy(out);
    } else {
        status = cairo_surface_write_to_png(src, tmp.c_str());
    }
    if (status != 0 || !favicon_cache::commit(root, host)) {  // 0 = CAIRO_STATUS_SUCCESS
        fs::remove(tmp, ec);
        return;
    }
    rebuild_bookmarks_bar();  // the bar shows the new icon at once
}

// After a removal: the icon goes when no other bookmark is on the same host.
void BrowserApp::forget_bookmark_icon(const std::string& url) {
    const std::string host = favicon_cache::host_of(url);
    if (host.empty()) return;
    for (const auto& b : bookmarks_.page_bookmarks())
        if (favicon_cache::host_of(b.url) == host) return;
    favicon_cache::remove(bookmark_icon_root(), host);
}

namespace {
// Decodes downloaded icon bytes with GdkPixbuf (ICO, PNG, JPEG, GIF; SVG only if a loader exists), scales to at most
// 128 px and writes a PNG. False when the bytes are not an image GdkPixbuf can read.
bool icon_bytes_to_png(const std::string& bytes, const std::string& out_path) {
    if (bytes.empty()) return false;
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
    if (!loader) return false;
    GError* err = nullptr;
    bool ok = gdk_pixbuf_loader_write(loader, reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size(), &err) != 0;
    if (err) { g_error_free(err); err = nullptr; }
    if (gdk_pixbuf_loader_close(loader, &err) == 0) ok = false;
    if (err) { g_error_free(err); err = nullptr; }
    GdkPixbuf* pb = ok ? gdk_pixbuf_loader_get_pixbuf(loader) : nullptr;  // borrowed
    if (pb) {
        const int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
        constexpr int kMaxSide = 128;  // an icon, not a picture
        GdkPixbuf* small = nullptr;
        if (w > 0 && h > 0 && std::max(w, h) > kMaxSide) {
            const double k = static_cast<double>(kMaxSide) / std::max(w, h);
            small = gdk_pixbuf_scale_simple(pb, std::max(1, static_cast<int>(std::lround(w * k))),
                                            std::max(1, static_cast<int>(std::lround(h * k))), GDK_INTERP_BILINEAR);
        }
        GdkPixbuf* use = small ? small : pb;
        ok = w > 0 && h > 0 && use && gdk_pixbuf_save(use, out_path.c_str(), "png", &err, nullptr) != 0;
        if (err) g_error_free(err);
        if (small) g_object_unref(small);
    } else {
        ok = false;
    }
    g_object_unref(loader);
    return ok;
}
}  // namespace

// Starts downloads for bookmarked hosts without an icon. Rules (favicon_cache::fetch_host): never in whole-browser Tor
// mode, never for hosts with a "tor" or "iso" site rule, only public http(s) names. Privacy: requests go only to
// sites the user bookmarked. A host is tried once per run, and not again for a week after a failure (failed.tsv).
void BrowserApp::fetch_missing_bookmark_icons() {
    if (config_.tor_whole_browser) return;
    const std::string root = bookmark_icon_root();
    const long long now = static_cast<long long>(std::time(nullptr));
    const favicon_cache::Failures failed = favicon_cache::read_failures(root);
    for (const auto& b : bookmarks_.page_bookmarks()) {
        const std::string plain = favicon_cache::host_of(b.url);
        if (plain.empty()) continue;
        // A rule for www.example.com also covers a bookmark that host_of() shows as example.com.
        const std::string mode = site_rules_.mode_for("www." + plain);
        const std::string host = favicon_cache::fetch_host(b.url, config_.tor_whole_browser, mode);
        if (host.empty() || icon_fetch_tried_.count(host) || favicon_cache::has(root, host) ||
            favicon_cache::recently_failed(failed, host, now))
            continue;
        icon_fetch_tried_.insert(host);
        icon_fetch_queue_.push_back(host);
    }
    pump_icon_fetches();
}

void BrowserApp::pump_icon_fetches() {
    struct Msg { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; std::string host; favicon_fetch::Result res; };
    while (icon_fetch_running_ < 3 && !icon_fetch_queue_.empty()) {
        const std::string host = icon_fetch_queue_.front();
        icon_fetch_queue_.pop_front();
        ++icon_fetch_running_;
        auto alive = app_alive_flag();
        const std::string ua = build_user_agent();
        BrowserApp* app = this;
        std::thread([app, alive, host, ua]() {
            favicon_fetch::Result r = favicon_fetch::fetch_icon(host, ua);
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<Msg> m(static_cast<Msg*>(d));
                if (!m->alive || !m->alive->load()) return 0;
                m->app->finish_icon_fetch(m->host, static_cast<int>(m->res.outcome), m->res.bytes);
                return 0;
            }, new Msg{app, alive, host, std::move(r)});
        }).detach();
    }
}

// On the UI thread: stores a fetched icon (decoded and re-saved as PNG, then the normal commit checks) or remembers
// the failure. An icon the visited page already saved is never overwritten by a fetched one.
void BrowserApp::finish_icon_fetch(const std::string& host, int outcome_int, const std::string& bytes) {
    if (icon_fetch_running_ > 0) --icon_fetch_running_;
    const auto outcome = static_cast<favicon_fetch::Outcome>(outcome_int);
    const std::string root = bookmark_icon_root();
    const long long now = static_cast<long long>(std::time(nullptr));
    bool still_bookmarked = false;
    for (const auto& b : bookmarks_.page_bookmarks())
        if (favicon_cache::host_of(b.url) == host) { still_bookmarked = true; break; }
    if (still_bookmarked && !config_.tor_whole_browser) {
        if (outcome == favicon_fetch::Outcome::Icon) {
            if (!favicon_cache::has(root, host)) {
                std::error_code ec;
                fs::create_directories(favicon_cache::dir_of(root), ec);
                const std::string tmp = favicon_cache::temp_path_for(root, host).string();
                if (!tmp.empty() && icon_bytes_to_png(bytes, tmp) && favicon_cache::commit(root, host)) {
                    favicon_cache::clear_failure(root, host);
                    rebuild_bookmarks_bar();  // the bar shows the new icon at once; open pages are not reloaded
                } else {
                    if (!tmp.empty()) fs::remove(tmp, ec);
                    favicon_cache::note_failure(root, host, now);
                }
            }
        } else if (outcome == favicon_fetch::Outcome::Failed) {
            favicon_cache::note_failure(root, host, now);
        }
    }
    pump_icon_fetches();
}

void BrowserApp::bookmarks_changed() {
    update_bookmark_button();
    rebuild_bookmarks_bar();
}

// ==================== BOOKMARKS BAR ====================
void BrowserApp::toggle_bookmarks_bar() {
    config_.bookmarks_bar_enabled = !config_.bookmarks_bar_enabled;
    config_.save();
    apply_bookmarks_bar();
    show_status_toast(std::string("BOOKMARKS BAR -> ") + (config_.bookmarks_bar_enabled ? "ON" : "OFF"), 2800);
    // The switch on an open settings page follows the shortcut.
    if (current_tab_ && current_tab_->uri.rfind("perow://settings", 0) == 0)
        load_uri_in_tab(current_tab_, "perow://settings/?tab=browsing");
}

// Shows or hides the bar (setting, hidden in fullscreen like the toolbar) and keeps it directly under the toolbar,
// wherever the tab strip is (top, bottom, left and inline placements move only the tab bar).
void BrowserApp::apply_bookmarks_bar() {
    if (!bm_bar_scroll_ || !root_box_ || !home_bar_scroll_) return;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(root_box_));
    int home_at = -1, bar_at = -1, i = 0;
    for (GList* k = kids; k; k = k->next, ++i) {
        if (k->data == home_bar_scroll_) home_at = i;
        else if (k->data == bm_bar_scroll_) bar_at = i;
    }
    g_list_free(kids);
    if (home_at >= 0 && bar_at >= 0 && bar_at != home_at + 1)
        gtk_box_reorder_child(reinterpret_cast<GtkBox*>(root_box_), bm_bar_scroll_, bar_at < home_at ? home_at : home_at + 1);
    // always: shown everywhere; new_tab_only: only while the current tab shows the start page or an empty new tab; never: hidden.
    const std::string mode = config_.bookmarks_bar_mode_effective();
    bool wanted = mode == "always";
    if (mode == "new_tab_only" && current_tab_) {
        const std::string& u = current_tab_->uri;
        wanted = u.empty() || u == "about:blank" || u.rfind("perow://home", 0) == 0 || u == config_.new_tab_url();
    }
    const bool show = wanted && !is_window_fullscreen_ && !is_html_fullscreen_;
    if (!show) { gtk_widget_hide(bm_bar_scroll_); return; }
    if (!gtk_widget_get_visible(bm_bar_scroll_)) {
        rebuild_bookmarks_bar();
        gtk_widget_show(bm_bar_scroll_);
    }
}

void BrowserApp::open_bookmark(const std::string& url, bool new_tab) {
    const std::string target = normalize_user_input(url, config_);
    if (new_tab) open_tab(target, true);
    else navigate_active(target);
}

// [tabs] B72: middle click or Ctrl+click on a bookmark opens it in a tab behind the current one.
void BrowserApp::open_bookmark_background(const std::string& url) {
    open_tab(normalize_user_input(url, config_), false);
}

namespace {

// Pointer handling shared by the bar's buttons and the overflow list: middle click or Ctrl+click opens a new tab,
// right click (bar only) shows the context menu; a plain left click is the button's own "clicked".
struct BmClick { BrowserApp* app; std::string url; bool in_bar; };

gboolean bm_press(GtkWidget* w, GdkEvent* ev, gpointer d) {
    auto* c = static_cast<BmClick*>(d);
    if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
    guint button = 0, state = 0;
    gdk_event_get_button(ev, &button);
    gdk_event_get_state(ev, &state);
    if (button == 2 || (button == 1 && (state & GDK_CONTROL_MASK))) {
        if (!c->in_bar && c->app->bm_pop_) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(c->app->bm_pop_));
        c->app->open_bookmark_background(c->url);  // [tabs] B72
        return 1;
    }
    if (button == 3 && c->in_bar) { c->app->show_bookmark_menu(w, c->url); return 1; }
    return 0;
}

void bm_connect(GtkWidget* btn, BrowserApp* app, const std::string& url, bool in_bar) {
    g_signal_connect_data(btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* c = static_cast<BmClick*>(d);
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        if (!c->in_bar && c->app->bm_pop_) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(c->app->bm_pop_));
        c->app->open_bookmark(c->url, false);
    }), new BmClick{app, url, in_bar}, +[](gpointer d, void*) { delete static_cast<BmClick*>(d); }, 0);
    g_signal_connect_data(btn, "button-press-event", reinterpret_cast<GCallback>(bm_press),
                          new BmClick{app, url, in_bar}, +[](gpointer d, void*) { delete static_cast<BmClick*>(d); }, 0);
}

// 16 px icon of a bookmark: its cached site icon, else the globe.
GtkWidget* bm_icon(const std::string& root, const std::string& url, int side) {
    GtkWidget* ic = favicon_image(root, favicon_cache::host_of(url), side);
    if (ic) return ic;
    ic = gtk_icons::make("globe", false, side);
    gtk_style_context_remove_class(gtk_widget_get_style_context(ic), "icon");  // its CSS size would override `side`
    return ic;
}

std::string bm_title(const PageBookmark& b) {
    if (!b.title.empty()) return b.title;
    const std::string host = favicon_cache::host_of(b.url);
    return host.empty() ? b.url : host;
}

}  // namespace

void BrowserApp::rebuild_bookmarks_bar() {
    if (!bm_bar_) return;
    if (bm_pop_) { gtk_widget_destroy(bm_pop_); bm_pop_ = nullptr; }
    clear_container(bm_bar_);
    bm_buttons_.clear();
    bm_more_btn_ = nullptr;
    bm_fitted_ = 0;
    bm_fit_width_ = -1;
    if (config_.bookmarks_bar_mode_effective() == "never") return;  // built when the bar is shown (apply_bookmarks_bar)
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    const int side = static_cast<int>(std::lround(16 * sc));
    const auto& all = bookmarks_.page_bookmarks();
    if (all.empty()) {
        GtkWidget* empty = gtk_label_new("Bookmark a page with Ctrl+D and it shows up here");
        gtk_style_context_add_class(gtk_widget_get_style_context(empty), "bm-empty");
        gtk_widget_set_margin_start(empty, 4);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(bm_bar_), empty, 0, 0, 0);
    }
    constexpr size_t kMaxButtons = 60;  // the rest only exist in the overflow list
    const std::string root = bookmark_icon_root();
    for (size_t i = 0; i < all.size() && i < kMaxButtons; ++i) {
        const PageBookmark& bm = all[i];
        GtkWidget* b = gtk_button_new();
        gtk_widget_set_focus_on_click(b, 0);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "bm-item");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, static_cast<gint>(std::lround(6 * sc)));
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), bm_icon(root, bm.url, side), 0, 0, 0);
        GtkWidget* lbl = gtk_label_new(bm_title(bm).c_str());
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);  // end
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 18);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 0, 0, 0);
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
        gtk_widget_set_tooltip_text(b, bm.url.c_str());
        bm_connect(b, this, bm.url, true);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(bm_bar_), b, 0, 0, 0);
        bm_buttons_.push_back(b);
    }
    // The "»" for what does not fit: always built, shown by fit_bookmarks_bar() when needed.
    bm_more_btn_ = gtk_button_new_with_label("\xC2\xBB");
    gtk_widget_set_focus_on_click(bm_more_btn_, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(bm_more_btn_), "bm-more");
    gtk_widget_set_tooltip_text(bm_more_btn_, "More bookmarks");
    gtk_widget_set_no_show_all(bm_more_btn_, 1);
    horeyeus_signal_connect(bm_more_btn_, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        if (!app_alive_flag() || !app_alive_flag()->load()) return;
        static_cast<BrowserApp*>(d)->show_bookmark_overflow();
    }), this);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(bm_bar_), bm_more_btn_, 0, 0, 0);
    gtk_widget_show_all(bm_bar_);
    gtk_widget_hide(bm_more_btn_);
    bm_schedule_fit(this);
}

// Hides the buttons that do not fit and shows "»" instead. Runs from an idle (never inside size-allocate) and only
// for a new width or a rebuild, so it cannot start a resize loop.
void BrowserApp::fit_bookmarks_bar() {
    if (!bm_bar_scroll_ || !bm_more_btn_ || !gtk_widget_get_visible(bm_bar_scroll_)) return;
    const int avail = gtk_widget_get_allocated_width(bm_bar_scroll_);
    if (avail <= 1) return;  // not laid out yet; the first size-allocate comes back here
    bm_fit_width_ = avail;
    if (bm_buttons_.empty()) return;
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    const int gap = 2, pad = static_cast<int>(std::lround(16 * sc)) + 2;
    // A hidden widget reports no width: show everything to measure, then hide what does not fit.
    std::vector<int> widths;
    for (GtkWidget* b : bm_buttons_) {
        gtk_widget_show(b);
        gint min_w = 0, nat_w = 0;
        gtk_widget_get_preferred_width(b, &min_w, &nat_w);
        widths.push_back(nat_w + gap);
    }
    gtk_widget_show(bm_more_btn_);
    gint more_min = 0, more_nat = 0;
    gtk_widget_get_preferred_width(bm_more_btn_, &more_min, &more_nat);
    int total = 0;
    for (int w : widths) total += w;
    const size_t bookmarks = bookmarks_.page_bookmarks().size();
    size_t fit = widths.size();
    if (bookmarks > bm_buttons_.size() || total > avail - pad) {
        const int budget = avail - pad - more_nat - gap;
        int used = 0;
        fit = 0;
        while (fit < widths.size() && used + widths[fit] <= budget) used += widths[fit++];
    }
    for (size_t i = 0; i < bm_buttons_.size(); ++i) gtk_widget_set_visible(bm_buttons_[i], i < fit);
    gtk_widget_set_visible(bm_more_btn_, fit < bookmarks);
    bm_fitted_ = fit;
}

// Right-click menu of a bar button, built like the other popover menus.
void BrowserApp::show_bookmark_menu(GtkWidget* anchor, const std::string& url) {
    if (!anchor) return;
    if (bm_pop_) { gtk_widget_destroy(bm_pop_); bm_pop_ = nullptr; }
    bm_pop_ = gtk_popover_new(anchor);
    gtk_style_context_add_class(gtk_widget_get_style_context(bm_pop_), "menu-popover");
    gtk_popover_set_position(reinterpret_cast<GtkPopover*>(bm_pop_), GTK_POS_BOTTOM);
    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(outer, 4);
    gtk_widget_set_margin_end(outer, 4);
    gtk_widget_set_margin_top(outer, 4);
    gtk_widget_set_margin_bottom(outer, 4);
    gtk_widget_set_size_request(outer, static_cast<gint>(std::lround(200 * std::clamp(config_.ui_scale, 0.75, 2.0))), -1);
    struct Act { BrowserApp* app; std::string url; int what; };
    const struct { const char* label; const char* icon; int what; } rows[] = {
        {"Open in new tab", "plus", 0}, {"Copy link", "copy", 1}, {"Remove bookmark", "trash", 2}};
    for (const auto& r : rows) {
        GtkWidget* b = gtk_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "menu-row");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget* ic = gtk_icons::make(r.icon, false, 18);
        gtk_style_context_add_class(gtk_widget_get_style_context(ic), "icon-sm");
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), ic, 0, 0, 0);
        GtkWidget* lbl = gtk_label_new(r.label);
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 1, 1, 0);
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            auto* a = static_cast<Act*>(d);
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            if (a->app->bm_pop_) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(a->app->bm_pop_));
            // Deferred: removing rebuilds the bar, which destroys the button and menu handling this click.
            struct Later { BrowserApp* app; std::string url; int what; std::shared_ptr<std::atomic<bool>> alive; };
            g_idle_add(+[](gpointer p) -> gboolean {
                std::unique_ptr<Later> l(static_cast<Later*>(p));
                if (!l->alive || !l->alive->load()) return 0;
                BrowserApp* app = l->app;
                if (l->what == 0) {
                    app->open_bookmark(l->url, true);
                } else if (l->what == 1) {
                    app->copy_text_to_clipboard(l->url);
                    app->show_status_toast("COPIED LINK: " + l->url, 2800);
                } else {
                    app->bookmarks_.remove_page(l->url);
                    app->forget_bookmark_icon(l->url);
                    app->bookmarks_changed();
                    if (app->current_tab_ && app->current_tab_->uri.rfind("perow://bookmarks", 0) == 0)
                        app->load_uri_in_tab(app->current_tab_, "perow://bookmarks/");
                    app->show_status_toast_action("REMOVED BOOKMARK: " + l->url, "Undo", [app]() { app->undo_bookmark_removal(); });  // [data] B94
                }
                return 0;
            }, new Later{a->app, a->url, a->what, app_alive_flag()});
        }), new Act{this, url, r.what}, +[](gpointer d, void*) { delete static_cast<Act*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(outer), b, 0, 1, 0);
    }
    gtk_container_add(reinterpret_cast<GtkContainer*>(bm_pop_), outer);
    gtk_widget_show_all(outer);
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(bm_pop_));
}

// "»" popover: the bookmarks the bar had no room for.
void BrowserApp::show_bookmark_overflow() {
    if (!bm_more_btn_) return;
    if (bm_pop_) { gtk_widget_destroy(bm_pop_); bm_pop_ = nullptr; }
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    const gint width = static_cast<gint>(std::lround(320 * sc));
    bm_pop_ = gtk_popover_new(bm_more_btn_);
    gtk_style_context_add_class(gtk_widget_get_style_context(bm_pop_), "menu-popover");
    gtk_popover_set_position(reinterpret_cast<GtkPopover*>(bm_pop_), GTK_POS_BOTTOM);
    GtkWidget* list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_size_request(list, width, -1);
    const auto& all = bookmarks_.page_bookmarks();
    const std::string root = bookmark_icon_root();
    const int side = static_cast<int>(std::lround(16 * sc));
    for (size_t i = bm_fitted_; i < all.size(); ++i) {
        GtkWidget* b = gtk_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "menu-row");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), bm_icon(root, all[i].url, side), 0, 0, 0);
        GtkWidget* lbl = gtk_label_new(bm_title(all[i]).c_str());
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 34);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 1, 1, 0);
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
        gtk_widget_set_tooltip_text(b, all[i].url.c_str());
        bm_connect(b, this, all[i].url, false);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(list), b, 0, 1, 0);
    }
    GtkWidget* scroller = gtk_scrolled_window_new(nullptr, nullptr);
    auto* ssw = reinterpret_cast<GtkScrolledWindow*>(scroller);
    gtk_scrolled_window_set_policy(ssw, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_width(ssw, width);
    gtk_scrolled_window_set_max_content_width(ssw, width);
    gtk_scrolled_window_set_propagate_natural_height(ssw, 1);
    gtk_scrolled_window_set_max_content_height(ssw, static_cast<gint>(std::lround(360 * sc)));
    gtk_container_add(reinterpret_cast<GtkContainer*>(scroller), list);
    gtk_container_add(reinterpret_cast<GtkContainer*>(bm_pop_), scroller);
    gtk_widget_show_all(scroller);
    gtk_popover_popup(reinterpret_cast<GtkPopover*>(bm_pop_));
}

// ==================== PRIVACY TIER SIDEBAR ====================

void BrowserApp::toggle_privacy_panel() {
    if (gtk_widget_is_visible(privacy_panel_)) close_privacy_panel();
    else open_privacy_panel();
}

void BrowserApp::open_privacy_panel() {
    gtk_style_context_add_class(gtk_widget_get_style_context(privacy_btn_), "panel-active");
    gtk_widget_show_all(privacy_panel_);
    gint pw = gtk_widget_get_allocated_width(paned_);
    if (pw > 560) gtk_paned_set_position(reinterpret_cast<GtkPaned*>(paned_), pw - 390);
    render_privacy_panel();
}

void BrowserApp::close_privacy_panel() {
    gtk_widget_hide(privacy_panel_);
    gtk_style_context_remove_class(gtk_widget_get_style_context(privacy_btn_), "panel-active");
}

void BrowserApp::render_privacy_panel() {
    clear_container(privacy_body_box_);
    const auto& st = privacy_.stats();
    int scale_pct = static_cast<int>(std::round(config_.ui_scale * 100.0));
    bool cur_iso = current_tab_ && current_tab_->isolated;
    bool cur_tor = current_tab_ && current_tab_->tor_enabled;

    std::string cur_host = current_tab_ ? PrivacyManager::extract_site_host(current_tab_->uri) : "";
    bool cur_saved = !cur_host.empty() && privacy_.is_site_saved(cur_host);

    std::ostringstream info;
    info << "PEROW // PRIVACY SHIELD\n"
         << "Tab Isolation : " << (config_.isolate_tabs ? "ON (All New Tabs)" : (cur_iso ? "ACTIVE TAB [ISO]" : "OFF (default)")) << "\n"
         << "Tor Routing   : " << (config_.tor_whole_browser ? ("WHOLE BROWSER (" + active_tor_proxy_uri_ + ")")
                                                             : (cur_tor ? ("ACTIVE TAB (" + active_tor_proxy_uri_ + ")") : "OFF (default)")) << "\n"
         << "JS Blocker    : " << (config_.js_blocker_enabled ? "BLOCKING EXTERNAL JS" : "OFF (default)") << "\n"
         << "Saved Sites   : " << privacy_.saved_sites().size() << (cur_saved ? (" (current: " + cur_host + ")") : "") << "\n"
         << "Window Scale  : " << scale_pct << "%\n"
         << "Cache Policy  : AUTO-DELETE ON EXIT\n"
         << "Trackers / Ck : " << st.observed_trackers << " trackers | " << st.cookie_count << " cookies";
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), make_wrapped_lbl(info.str(), "panel-summary"), 0, 1, 2);

    auto add_btn = [&](const std::string& lbl, const char* cls, std::function<void()> fn) {
        GtkWidget* b = gtk_button_new_with_label(lbl.c_str());
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        if (cls && *cls) gtk_style_context_add_class(gtk_widget_get_style_context(b), cls);
        auto* cb = new std::function<void()>(std::move(fn));
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            (*static_cast<std::function<void()>*>(d))();
        }), cb, +[](gpointer d, void*) { delete static_cast<std::function<void()>*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), b, 0, 1, 2);
    };

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("PER-SITE DATA & OPT-IN PRIVACY:", "panel-title"), 0, 1, 4);

    if (!cur_host.empty() && !cur_iso && !cur_tor && !config_.tor_whole_browser) {
        const std::string keep_site = site_modes::base_domain(cur_host);
        const bool keep_on = gtk_kept::is_on(config_, privacy_, keep_site);
        add_btn(std::string("STAY SIGNED IN: ") + (keep_on ? "ON (" : "OFF (") + keep_site + ")", keep_on ? "toggle-on" : "",
                [this]() { toggle_save_current_site(); });
    }
    add_btn("MANAGE SAVED SITES & PRIVACY SETTINGS", "", [this]() { open_settings("privacy"); });

    add_btn(config_.isolate_tabs ? "TAB ISOLATION: ON (Click to Turn OFF)" : "TAB ISOLATION: OFF (Isolate New Tabs)",
            config_.isolate_tabs ? "toggle-on" : "",
            [this]() { toggle_tab_isolation_mode(); });

    add_btn(cur_iso ? "ACTIVE TAB: ISOLATED [ISO] (Turn OFF)" : "ISOLATE ACTIVE TAB",
            cur_iso ? "toggle-on" : "",
            [this]() { toggle_active_tab_isolation(); });

    add_btn("+ OPEN NEW ISOLATED TAB", "",
            [this]() { open_tab("perow://home/", true, true, false); });

    add_btn(config_.tor_whole_browser ? "WHOLE-BROWSER TOR: ON (Click to Turn OFF)" : "WHOLE-BROWSER TOR: OFF (Route All Tabs)",
            config_.tor_whole_browser ? "toggle-tor" : "",
            [this]() { toggle_tor_whole_browser(); });

    add_btn(cur_tor ? "ACTIVE TAB TOR: ON [TOR] (Turn OFF)" : "RUN ACTIVE TAB IN TOR",
            cur_tor ? "toggle-tor" : "",
            [this]() { toggle_active_tab_tor(); });

    add_btn("+ OPEN NEW TOR TAB", "",
            [this]() { open_tab("perow://home/", true, true, true); });

    add_btn(config_.js_blocker_enabled ? "JS BLOCKER: ON (Click to Turn OFF)" : "JS BLOCKER: OFF (Block Site JS)",
            config_.js_blocker_enabled ? "toggle-warn" : "",
            [this]() { toggle_js_blocker(); });

    // Window Scale Changer row
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("WINDOW SCALE CHANGER (" + std::to_string(scale_pct) + "%):", "panel-title"), 0, 1, 4);
    GtkWidget* srow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    auto add_scale_btn = [&](const char* lbl, double val, bool is_delta) {
        GtkWidget* b = gtk_button_new_with_label(lbl);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "plain-btn");
        auto* cb = new std::function<void()>([this, val, is_delta]() {
            if (is_delta) adjust_window_scale(val, false);
            else set_window_scale(val, true);
        });
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            (*static_cast<std::function<void()>*>(d))();
        }), cb, +[](gpointer d, void*) { delete static_cast<std::function<void()>*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(srow), b, 1, 1, 0);
    };
    add_scale_btn("-10%", -0.10, true);
    add_scale_btn("100%", 1.00, false);
    add_scale_btn("+10%", 0.10, true);
    add_scale_btn("150%", 1.50, false);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), srow, 0, 1, 2);

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("SESSION & TRACKER SHIELD:", "panel-title"), 0, 1, 4);
    add_btn("SAVE ALL BROWSING DATA", "", [this]() { execute_command("s"); });
    add_btn("REMOVE TRACKERS ONLY", "", [this]() { execute_command("rt"); });
    add_btn("REMOVE ALL COOKIES", "", [this]() { execute_command("rc"); });
    add_btn("PURGE CACHE NOW", "", [this]() { execute_command("c"); });
    add_btn("SETTINGS, THEMES & EXTENSIONS", "", [this]() { open_settings("general"); });
    add_btn("SPLIT-SCREEN TABS", "", [this]() { toggle_split_screen(); });

    gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                       make_wrapped_lbl("All settings & site data controls are built into Settings (Ctrl+,).", "panel-meta"), 0, 1, 4);

    {   // [gaps] A48: the top 3 blocked trackers of this session (memory only) as plain rows, and a link row to the full page
        const std::vector<std::string> rows = ui_gaps::top_blocked_rows(privacy_.top_blocked(3), 3);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                           make_wrapped_lbl("TOP BLOCKED TRACKERS (THIS SESSION):", "panel-title"), 0, 1, 4);
        if (rows.empty()) gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), make_wrapped_lbl("Nothing blocked yet.", "panel-meta"), 0, 1, 2);
        for (const auto& r : rows) gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_), make_wrapped_lbl(r, "panel-meta"), 0, 1, 2);
        add_btn("PRIVACY REPORT", "", [this]() { open_tab("perow://privacy-report/", true); });
    }

    if (!privacy_.observed_trackers().empty()) {
        std::ostringstream tl;
        tl << "Observed Tracker Hosts (" << privacy_.observed_trackers().size() << "):\n";
        for (const auto& h : privacy_.observed_trackers()) tl << "  - " << h << "\n";
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(privacy_body_box_),
                           make_wrapped_lbl(tl.str(), "panel-meta"), 0, 1, 4);
    }

    gtk_widget_show_all(privacy_body_box_);
}

std::vector<WebKitWebView*> BrowserApp::all_web_views() const {
    std::vector<WebKitWebView*> v;
    for (const auto& t : tabs_) if (t->web_view) v.push_back(t->web_view);
    return v;
}

std::vector<std::string> BrowserApp::all_open_urls() const {
    std::vector<std::string> urls;
    for (const auto& t : tabs_) if (!config_.tor_whole_browser && !t->uri.empty() && !t->isolated && !t->tor_enabled) urls.push_back(t->uri);
    return urls;
}

// ==================== KEYBOARD SHORTCUTS AND RECORDING ====================

gboolean BrowserApp::on_window_bar_press(GtkWidget* w, GdkEvent* ev, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    guint button = 0; gdk_event_get_button(ev, &button);
    if (button != 1) return 0;
    double rx = 0, ry = 0; gdk_event_get_root_coords(ev, &rx, &ry);
    int ox = 0, oy = 0; gdk_window_get_origin(gtk_widget_get_window(w), &ox, &oy);
    auto* win = reinterpret_cast<GtkWindow*>(w);
    // Undecorated window: a press within 6px of an edge or corner resizes it. Only presses that reach the
    // toplevel count (chrome gaps, the win-row); the WebKit view and buttons keep their own presses.
    if (!gtk_window_is_maximized(win) && !app->is_window_fullscreen_ && !app->is_html_fullscreen_ &&
        gdk_event_get_event_type(ev) != GDK_2BUTTON_PRESS) {
        GtkAllocation wa{}; gtk_widget_get_allocation(w, &wa);
        constexpr double kGrip = 6;
        const double px = rx - ox, py = ry - oy;
        const bool l = px < kGrip, r = px >= wa.width - kGrip, t = py < kGrip, b = py >= wa.height - kGrip;
        if (l || r || t || b) {
            const gint edge = t ? (l ? GDK_WINDOW_EDGE_NORTH_WEST : r ? GDK_WINDOW_EDGE_NORTH_EAST : GDK_WINDOW_EDGE_NORTH)
                            : b ? (l ? GDK_WINDOW_EDGE_SOUTH_WEST : r ? GDK_WINDOW_EDGE_SOUTH_EAST : GDK_WINDOW_EDGE_SOUTH)
                                : (l ? GDK_WINDOW_EDGE_WEST : GDK_WINDOW_EDGE_EAST);
            gtk_window_begin_resize_drag(win, edge, 1, static_cast<int>(rx), static_cast<int>(ry), gdk_event_get_time(ev));
            return 1;
        }
    }
    if (!app->win_row_ || !gtk_widget_get_visible(app->win_row_)) return 0;
    GtkAllocation a{}; gtk_widget_get_allocation(app->win_row_, &a);
    const double y = ry - oy;
    if (y < a.y || y >= a.y + a.height) return 0;
    if (gdk_event_get_event_type(ev) == GDK_2BUTTON_PRESS) {
        if (gtk_window_is_maximized(win)) gtk_window_unmaximize(win); else gtk_window_maximize(win);
        return 1;
    }
    gtk_window_begin_move_drag(win, 1, static_cast<int>(rx), static_cast<int>(ry), gdk_event_get_time(ev));
    return 1;
}

gboolean BrowserApp::on_window_key_press(GtkWidget*, GdkEvent* event, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    guint keyval = 0, state = 0;
    gdk_event_get_keyval(event, &keyval);
    gdk_event_get_state(event, &state);
    bool ctrl = (state & GDK_CONTROL_MASK) != 0;
    bool shift = (state & GDK_SHIFT_MASK) != 0;
    bool alt = (state & GDK_MOD1_MASK) != 0;
    bool super = (state & GDK_SUPER_MASK) != 0;
    const gchar* raw_name = gdk_keyval_name(keyval);
    const std::string key_name = keybinds::key_from_display(raw_name ? raw_name : "");

    // Lone-modifier taps (e.g. Right Shift) fire on release only if nothing else was pressed meanwhile.
    if (keybinds::is_modifier_key(key_name)) { app->tap_pending_ = key_name; app->tap_time_ = gdk_event_get_time(event); }
    else app->tap_pending_.clear();

    // Settings > Shortcuts: the next key combo becomes the new shortcut (Esc cancels).
    if (!app->kb_recording_.empty()) {
        if (keyval == GDK_KEY_Escape && !ctrl && !alt && !shift) {
            app->kb_recording_.clear();
            app->show_status_toast("Shortcut recording cancelled.");
            return 1;
        }
        if (keybinds::is_modifier_key(key_name)) return 1;  // wait: a combo key or a tap on release
        std::string combo;
        if (ctrl) combo += "ctrl+";
        if (alt) combo += "alt+";
        if (shift) combo += "shift+";
        if (super) combo += "super+";
        app->finish_shortcut_recording(combo + key_name);
        return 1;
    }

    // Quick find open: it owns the keyboard. Its own keys are handled, everything else goes to its entry and no
    // browser shortcut fires underneath.
    if (app->palette_open()) {
        app->tap_pending_.clear();
        return app->palette_key(keyval, state) ? 1 : 0;
    }
    // [tabs] A54: the tab search owns the keyboard while it is open, the same way.
    if (app->tab_search_open()) {
        app->tap_pending_.clear();
        return app->tab_search_key(keyval, state) ? 1 : 0;
    }

    if (app->switcher_win_) {
        if (keyval == GDK_KEY_Escape) { app->close_tab_switcher(false); return 1; }
        if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) { app->close_tab_switcher(true); return 1; }
        if (keyval == GDK_KEY_Right || keyval == GDK_KEY_Down || keyval == GDK_KEY_Tab) {
            app->switcher_move(keyval == GDK_KEY_Down ? 4 : 1); return 1;
        }
        if (keyval == GDK_KEY_Left || keyval == GDK_KEY_Up || keyval == GDK_KEY_ISO_Left_Tab) {
            app->switcher_move(keyval == GDK_KEY_Up ? -4 : -1); return 1;
        }
    }

    if (app->site_bar_ && gtk_widget_is_visible(app->site_bar_) && !ctrl && !alt) {
        if (keyval == GDK_KEY_1 || keyval == 0xffb1) { app->answer_site_mode_bar("iso"); return 1; }
        if (keyval == GDK_KEY_1 + 1 || keyval == 0xffb2) { app->answer_site_mode_bar("tor"); return 1; }
        if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) { app->answer_site_mode_bar("std"); return 1; }
        if (keyval == GDK_KEY_Escape) { app->answer_site_mode_bar("cancel"); return 1; }
    }

    if (ctrl && app->config_.vim_mode_enabled && keyval == GDK_KEY_semicolon) { app->open_command_prompt(); return 1; }
    if (app->config_.vim_mode_enabled && keyval == GDK_KEY_colon && !ctrl && !alt) {
        GtkWidget* focused = gtk_window_get_focus(reinterpret_cast<GtkWindow*>(app->window_));
        bool in_entry = (focused == app->url_entry_ || focused == app->cmd_entry_ || focused == app->find_entry_);
        bool in_wv = (app->current_tab_ && focused == reinterpret_cast<GtkWidget*>(app->current_tab_->web_view));
        if (!in_entry && !in_wv) { app->open_command_prompt(); return 1; }
    }
    if (keyval == GDK_KEY_F11 && !ctrl && !alt) { app->toggle_browser_fullscreen(); return 1; }
    if (keyval == GDK_KEY_Escape && !ctrl && !alt) {
        if (app->menu_popover_ && gtk_widget_is_visible(app->menu_popover_)) {
            gtk_popover_popdown(reinterpret_cast<GtkPopover*>(app->menu_popover_));
            return 1;
        }
        if (app->is_auto_media_fullscreen_) { app->leave_media_fullscreen(true); return 1; }
        if (app->is_html_fullscreen_) { return 0; }
        if (app->is_window_fullscreen_) { app->toggle_browser_fullscreen(); return 1; }
        if (gtk_widget_is_visible(app->cmd_bar_)) { app->close_command_prompt(); return 1; }
        if (gtk_widget_is_visible(app->find_bar_)) { app->close_find_bar(); return 1; }
        if (app->current_tab_ && app->current_tab_->web_view) webkit_web_view_stop_loading(app->current_tab_->web_view);
        return 0;
    }

    // Rebindable shortcuts (Settings > Shortcuts).
    const std::string action = app->keymap_.match(ctrl, alt, shift, super, key_name);
    if (!action.empty()) { app->run_action(action); return 1; }

    // Fixed: Ctrl+1..9 jump to a tab.
    if (ctrl && !alt && keyval >= GDK_KEY_1 && keyval <= GDK_KEY_9) {
        app->select_tab_index(static_cast<size_t>(keyval - GDK_KEY_1));
        return 1;
    }
    return 0;
}

gboolean BrowserApp::on_window_key_release(GtkWidget*, GdkEvent* event, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    guint keyval = 0;
    gdk_event_get_keyval(event, &keyval);
    const gchar* raw_name = gdk_keyval_name(keyval);
    const std::string key_name = keybinds::key_from_display(raw_name ? raw_name : "");
    if (app->palette_open()) { app->tap_pending_.clear(); return 0; }
    if (app->tab_search_open()) { app->tap_pending_.clear(); return 0; }  // [tabs] A54
    if (app->tap_pending_.empty() || key_name != app->tap_pending_) { app->tap_pending_.clear(); return 0; }
    const guint held_ms = gdk_event_get_time(event) - app->tap_time_;
    app->tap_pending_.clear();
    if (held_ms > 400) return 0;  // a held modifier is not a tap
    if (!app->kb_recording_.empty()) { app->finish_shortcut_recording(key_name); return 1; }
    const std::string action = app->keymap_.action_for(key_name);
    if (action.empty()) return 0;
    app->run_action(action);
    return 1;
}

void BrowserApp::run_action(const std::string& id) {
    WebKitWebView* wv = (current_tab_ && current_tab_->web_view) ? current_tab_->web_view : nullptr;
    if (id == "tab_switcher") { if (switcher_win_) close_tab_switcher(true); else open_tab_switcher(); }
    else if (id == "tab_search") toggle_tab_search();  // [tabs] A54
    else if (id == "new_tab") open_tab(config_.new_tab_url(), true);
    else if (id == "new_window") {
        // Another window with one home tab, started the way a torn-off tab is (a new process).
        if (!spawn_browser_window(config_.homepage.empty() ? std::string("perow://home/") : config_.homepage))
            show_status_toast("Could not open a new window.", 5000);
    }
    else if (id == "new_iso_tab") open_tab("perow://home/", true, true, false);
    else if (id == "new_tor_tab") open_tab("perow://home/", true, true, true);
    else if (id == "reopen_tab") reopen_closed_tab();
    else if (id == "reopen_window") {
        std::optional<std::vector<ClosedTab>> w = g_closed_tabs.pop_window();
        if (!w) { show_status_toast("No closed window to reopen."); return; }
        closed_tabs_save();
        bool first = true;
        std::vector<ClosedTab> sorted = *w;
        std::stable_sort(sorted.begin(), sorted.end(), [](const ClosedTab& a, const ClosedTab& b) { return a.index < b.index; });
        for (const auto& ct : sorted) {
            BrowserTab* t = open_tab(ct.url, first);
            if (t && ct.pinned) set_tab_pinned(t, true, false);
            first = false;
        }
        show_status_toast("REOPENED WINDOW: " + std::to_string(sorted.size()) + " tab(s)");
    }
    else if (id == "save_offline") {
    if (!current_tab_ || !current_tab_->web_view || current_tab_->isolated || current_tab_->tor_enabled || config_.tor_whole_browser ||
        current_tab_->udp || !is_web_uri(current_tab_->uri)) {
        show_status_toast("Offline copies work for normal web pages (not private or Tor tabs).", 4000);
        return;
    }
    // [fix3] 5a: the browser's own "Page did not load" page is shown under the failed address; it is not the page to keep.
    if (reinterpret_cast<intptr_t>(g_object_get_data(current_tab_->web_view, "pw-error-page")) != 0) {
        show_status_toast("This page did not load, so there is nothing to save for offline reading.", 4500);
        return;
    }
    if (webkit_web_view_is_loading(current_tab_->web_view)) { show_status_toast("Wait until the page has finished loading.", 3500); return; }
    const std::string url = current_tab_->uri;
    if (url.size() > ReadingList::kMaxUrl) return;
    bool listed = false;
    for (const auto& it : reading_.items()) if (it.url == url) { listed = true; break; }
    if (!listed) {
        const auto r = reading_.add(url, current_tab_->title);
        for (const std::string& gone : reading_.take_evicted_offline_paths())
            delete_offline_copy((fs::path(bookmarks_.storage_dir()) / "reading_offline").string(), gone);
        if (r != ReadingList::AddResult::Added) { show_status_toast(r == ReadingList::AddResult::Full ? "Reading list is full (500)." : "This page cannot go on the reading list.", 4000); return; }
    }
    const fs::path dir = fs::path(bookmarks_.storage_dir()) / "reading_offline";
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) { show_status_toast("The offline folder could not be created.", 4000); return; }
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, ec);
    const std::string file = offline_file_for(dir, url).string();
    struct Ctx { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; WebKitWebView* view; std::string url, file; };
    GFile* gf = g_file_new_for_path(file.c_str());
    auto* c = new Ctx{this, app_alive_flag(), current_tab_->web_view, url, file};
    g_object_ref(c->view);
    webkit_web_view_save_to_file(c->view, gf, 0 /* WEBKIT_SAVE_MODE_MHTML */, nullptr,
        [](GObject* src, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(d));
            GError* err = nullptr;
            const bool ok = webkit_web_view_save_to_file_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
            if (err) g_error_free(err);
            g_object_unref(ctx->view);
            if (!ctx->alive || !ctx->alive->load()) return;
            if (ok && ctx->app->reading_.set_offline_path(ctx->url, ctx->file)) ctx->app->show_status_toast("Saved for offline reading", 4000);
            else { std::error_code e2; fs::remove(ctx->file, e2); ctx->app->show_status_toast("The offline copy could not be saved.", 4500); }
        }, c);
    g_object_unref(gf);
    }
    else if (id == "hide_element") {
        if (!wv || !is_web_uri(current_tab_->uri) || current_tab_->isolated || current_tab_->tor_enabled || config_.tor_whole_browser) {
            show_status_toast("Hiding elements works on normal web pages (not private or Tor tabs).", 4000);
            return;
        }
        tab_extra(wv).picker_until_ms = g_get_monotonic_time() / 1000 + 120000;
        eval_js_bool(wv, element_picker_js(), [this](WebKitWebView*, bool running) {
            if (running) show_status_toast("Click the element to hide. Esc cancels.", 5000);
            else show_status_toast("The element picker could not start on this page.", 4000);
        });
    }
    else if (id == "copy_text_link") {
        if (!wv || !is_web_uri(current_tab_->uri)) return;
        eval_js_text(wv, text_fragment_url_js(), [this](WebKitWebView*, bool has, std::string url) {
            if (has && is_web_uri(url) && url.size() < 8192) { copy_text_to_clipboard(url); show_status_toast("Link to the selected text copied", 3000); }
            else show_status_toast("Select some text on the page first.", 3500);
        });
    }
    else if (id == "print_selection") {
        if (!wv || !is_web_uri(current_tab_->uri)) { print_current_page(); return; }
        eval_js_bool(wv, print_selection_js(), [this](WebKitWebView*, bool started) { if (!started) print_current_page(); });
    }
    else if (id == "copy_markdown") {
        if (!wv || !is_web_uri(current_tab_->uri)) return;
        eval_js_text(wv, page_to_markdown_js(), [this](WebKitWebView*, bool has, std::string md) {
            if (has && !md.empty() && md.size() < 8 * 1024 * 1024) { copy_text_to_clipboard(md); show_status_toast("Page copied as Markdown", 3000); }
            else show_status_toast("No article found on this page to copy.", 4000);
        });
    }
    else if (id == "add_search_keyword") {
        if (!wv || !is_web_uri(current_tab_->uri)) return;
        const std::string page = current_tab_->uri;
        eval_js_text(wv, search_form_info_js(), [this, page](WebKitWebView* view, bool has, std::string json) {
            auto no = [this]() { show_status_toast("Click into a website's search box first, then try again.", 4500); };
            const gchar* now_uri = webkit_web_view_get_uri(view);
            if (!has || json.size() > 8192 || !now_uri || page != now_uri) { no(); return; }
            passkeys::Json j;
            if (!passkeys::json_parse(json, j, 6) || !j.is_object()) { no(); return; }
            std::string action, method, field;
            std::vector<std::pair<std::string, std::string>> others;
            for (const auto& m : j.members) {
                if (m.first == "action" && m.second.is_string()) action = m.second.string;
                else if (m.first == "method" && m.second.is_string()) method = m.second.string;
                else if (m.first == "field" && m.second.is_string()) field = m.second.string;
                else if (m.first == "others" && m.second.type == passkeys::Json::Type::Array)
                    for (const auto& pair : m.second.items)
                        if (pair.type == passkeys::Json::Type::Array && pair.items.size() == 2 && pair.items[0].is_string() && pair.items[1].is_string() && others.size() < 40)
                            others.emplace_back(pair.items[0].string, pair.items[1].string);
            }
            const auto kw = keyword_from_form(action, method, field, others);
            if (!kw) { show_status_toast("This search box cannot be added (it needs a plain GET search).", 5000); return; }
            std::vector<SearchKeyword> list = parse_keywords(config_.search_keywords);
            SearchKeyword add = *kw;
            add.key = keyword_key_for_host(add.name, list);
            if (add.key.empty() || add.url_template.size() > 1800) { show_status_toast("Could not make a keyword for this site.", 4000); return; }
            ask_bar_show(root_box_, site_bar_, "Add search keyword \"" + add.key + "\" for " + add.name + "? Then type \"" + add.key + " words\" in the address bar.", "Add",
                         [this, add]() {
                std::vector<SearchKeyword> cur = parse_keywords(config_.search_keywords);
                for (const auto& e : cur) if (e.key == add.key || e.url_template == add.url_template) { show_status_toast("That keyword already exists.", 3500); return; }
                cur.push_back(add);
                const std::string text = serialize_keywords(cur);
                if (text.size() > UserConfig::kMaxSearchKeywordsText) { show_status_toast("The keyword list is full.", 4000); return; }
                config_.search_keywords = text;
                config_.save();
                show_status_toast("Search keyword \"" + add.key + "\" added (rename it in Settings > Search)", 5000);
            });
        });
    }
    else if (id == "fill_address") {
        // Only on request, only on a web page, only with address autofill on and a saved address.
        if (!wv || !config_.autofill_enabled || config_.autofill_profile.empty() || !is_web_uri(current_tab_->uri)) return;
        eval_js_text(wv, autofill_fill_js(config_.autofill_profile), [this](WebKitWebView*, bool has, std::string n) {
            show_status_toast(has && n != "0" ? "Filled " + n + (n == "1" ? " field" : " fields") + " from your address" : std::string("No address fields found on this page."), 4000);
        });
    }
    else if (id == "page_info") {
        if (!current_tab_ || !current_tab_->web_view) return;
        BrowserTab* tab = current_tab_;
        const std::string url = is_go_url(tab->uri) ? go_target_url(tab->uri) : tab->uri;
        g_page_info_target = url.size() > 2048 ? std::string() : url;
        g_page_info_failed = reinterpret_cast<intptr_t>(g_object_get_data(tab->web_view, "pw-error-page")) == 2;
        g_page_info_certificate = (is_web_uri(url) && url.rfind("https://", 0) == 0 && !g_page_info_failed) ? certificate_for(tab->web_view) : page_facts::Certificate{};
        g_page_info_tor = tab->tor_enabled || config_.tor_whole_browser;
        g_page_info_private = tab->isolated || g_page_info_tor;
        g_page_info_cookies = 0;
        const std::string host = SitePrefs::host_of(url);
        auto open_it = [this]() {
            for (const auto& t : tabs_) if (t->uri.rfind("perow://page-info", 0) == 0) { select_tab(t.get()); load_uri_in_tab(t.get(), "perow://page-info/"); return; }
            open_tab("perow://page-info/", true);
        };
        WebKitWebsiteDataManager* mgr = tab->own_wdm ? tab->own_wdm : wdm_;
        WebKitCookieManager* cm = (mgr && !host.empty()) ? webkit_website_data_manager_get_cookie_manager(mgr) : nullptr;
        if (!cm) { open_it(); return; }
        struct Ctx { BrowserApp* app; WebKitCookieManager* cm; std::string host; std::function<void()> open_it; std::shared_ptr<std::atomic<bool>> alive; };
        webkit_cookie_manager_get_all_cookies(cm, nullptr, +[](GObject*, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> c(static_cast<Ctx*>(d));
            GError* err = nullptr;
            GList* list = webkit_cookie_manager_get_all_cookies_finish(c->cm, res, &err);
            if (err) g_error_free(err);
            int n = 0;
            for (GList* l = list; l; l = l->next) {
                auto* ck = static_cast<SoupCookie*>(l->data);
                std::string dom = soup_cookie_get_domain(ck) ? soup_cookie_get_domain(ck) : "";
                while (!dom.empty() && dom.front() == '.') dom.erase(dom.begin());
                for (auto& ch : dom) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (dom == c->host || (dom.size() > c->host.size() && dom.compare(dom.size() - c->host.size(), c->host.size(), c->host) == 0 &&
                                        dom[dom.size() - c->host.size() - 1] == '.') ||
                    (c->host.size() > dom.size() && c->host.compare(c->host.size() - dom.size(), dom.size(), dom) == 0 &&
                     c->host[c->host.size() - dom.size() - 1] == '.'))
                    ++n;
                soup_cookie_free(ck);
            }
            g_list_free(list);
            if (!c->alive || !c->alive->load()) return;
            g_page_info_cookies = n;
            c->open_it();
        }, new Ctx{this, cm, host, open_it, app_alive_flag()});
    }
    else if (id == "view_source") {
        if (!current_tab_ || !current_tab_->web_view) return;
        const std::string url = current_tab_->uri;
        if (!source_viewable(url)) { show_status_toast("The source of this page cannot be shown: only web and file pages have a viewable source.", 5000); return; }
        WebKitWebResource* res = webkit_web_view_get_main_resource(current_tab_->web_view);
        if (!res) { show_status_toast("This page has not loaded yet.", 4000); return; }
        struct Ctx { BrowserApp* app; WebKitWebResource* res; std::string url; std::shared_ptr<std::atomic<bool>> alive; };
        auto* ctx = new Ctx{this, res, url, app_alive_flag()};
        g_object_ref(res);
        webkit_web_resource_get_data(res, nullptr, +[](GObject*, GAsyncResult* r, gpointer d) {
            std::unique_ptr<Ctx> c(static_cast<Ctx*>(d));
            gsize len = 0;
            GError* err = nullptr;
            unsigned char* data = webkit_web_resource_get_data_finish(c->res, r, &len, &err);
            if (err) g_error_free(err);
            g_object_unref(c->res);
            if (!c->alive || !c->alive->load()) { if (data) g_free(data); return; }
            if (!data) { c->app->show_status_toast("The source of this page is not available.", 4000); return; }
            const bool cut = len > kSourceCap;
            g_source_text.assign(reinterpret_cast<const char*>(data), cut ? kSourceCap : len);
            g_free(data);
            if (cut) g_source_text += "\n... (shown up to 5 MB, the page is larger)\n";
            g_source_url = c->url;
            BrowserApp* app = c->app;
            for (const auto& t : app->tabs_) {
                if (t->uri.rfind("perow://source", 0) == 0) { app->select_tab(t.get()); app->load_uri_in_tab(t.get(), "perow://source/"); return; }
            }
            app->open_tab("perow://source/", true);
        }, ctx);
    }
    else if (id == "clear_data") {
        for (const auto& t : tabs_) if (t->uri.rfind("perow://clear-data", 0) == 0) { select_tab(t.get()); return; }
        open_tab("perow://clear-data/", true);
    }
    else if (id == "close_tab") close_current_tab_guarded();
    else if (id == "next_tab") cycle_tab(1);
    else if (id == "prev_tab") cycle_tab(-1);
    else if (id == "move_tab_right" || id == "move_tab_left") {
        // One slot along the strip; tab_move_to_index keeps a tab inside its pinned or unpinned group.
        size_t cur = tabs_.size();
        for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == current_tab_) { cur = i; break; }
        const bool right = id == "move_tab_right";
        if (cur < tabs_.size() && (right ? cur + 1 < tabs_.size() : cur > 0))
            tab_move_to_index(current_tab_, right ? cur + 1 : cur - 1, true);
    }
    else if (id == "focus_url") {
        gtk_widget_grab_focus(url_entry_);
        gtk_editable_select_region(reinterpret_cast<GtkEditable*>(url_entry_), 0, -1);
    }
    else if (id == "reload") { if (wv) { go_step_view_ = wv; webkit_web_view_reload(wv); } }
    else if (id == "close_window") { if (window_) gtk_window_close(reinterpret_cast<GtkWindow*>(window_)); }  // [keys] B42: the delete-event handler asks first
    else if (id == "quit_app") { if (window_) gtk_window_close(reinterpret_cast<GtkWindow*>(window_)); }  // [fix5] 3: same as the close button
    else if (id == "caret_browsing" || id == "zoom_text_only") {  // [keys] A85 / A87: session only, every open tab and every new one
        bool& flag = id == "caret_browsing" ? g_caret_browsing : g_zoom_text_only;
        flag = !flag;
        for (const auto& t : tabs_) if (t->web_view) keys_apply_view_settings(webkit_web_view_get_settings(t->web_view));
        show_status_toast(id == "caret_browsing" ? (flag ? "Caret browsing on" : "Caret browsing off")
                                                  : (flag ? "Zoom text only on" : "Zoom text only off"), 2500);
    }
    else if (id == "hard_reload") { if (wv) { go_step_view_ = wv; webkit_web_view_reload_bypass_cache(wv); } }  // [keys] B82
    else if (id == "back") { if (wv) { go_step_view_ = wv; webkit_web_view_go_back(wv); } }
    else if (id == "forward") { if (wv) { go_step_view_ = wv; webkit_web_view_go_forward(wv); } }
    else if (id == "find") open_find_bar();
    else if (id == "find_next" || id == "find_prev") {  // F3 / Shift+F3: the focus stays where it is
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(find_entry_));
        const find_seed::Step step = find_seed::step_for(id, t && *t);
        if (step == find_seed::Step::OpenBar) open_find_bar();
        else { gtk_widget_show_all(find_bar_); find_in_page(t, step == find_seed::Step::Next, step == find_seed::Step::Previous); }
    }
    else if (id == "palette") toggle_palette();
    else if (id == "bookmark") toggle_bookmark_current_page();
    else if (id == "downloads") open_downloads_page();
    else if (id == "history") open_history_page();
    else if (id == "bookmarks_bar") toggle_bookmarks_bar();
    else if (id == "mute") toggle_mute_current_tab();
    else if (id == "pin_tab") toggle_pin_tab(current_tab_);
    else if (id == "print") print_current_page();
    else if (id == "save_page") save_page_as();
    else if (id == "save_pdf") save_page_pdf();
    else if (id == "screenshot") take_screenshot(false);
    else if (id == "screenshot_full") take_screenshot(true);
    else if (id == "read_later") save_current_to_reading_list();
    else if (id == "settings") open_settings("general");
    else if (id == "menu") open_three_dots_menu();
    else if (id == "split") toggle_split_screen();
    else if (id == "ai_panel") toggle_ai_panel();
    else if (id == "zoom_in") adjust_zoom(0.1, false);
    else if (id == "zoom_out") adjust_zoom(-0.1, false);
    else if (id == "zoom_reset") adjust_zoom(0.0, true);
    else if (id == "fullscreen") toggle_browser_fullscreen();
    // Everyday commands (keybinds.hpp).
    else if (id == "home") on_home_clicked(nullptr, this);
    else if (id == "open_file") open_file_dialog();
    else if (id == "bookmarks_page") open_tab("perow://bookmarks/", true);
    else if (id == "reader") toggle_reader_mode();
    else if (id == "duplicate_tab") duplicate_current_tab();
    else if (id == "close_other_tabs" || id == "close_tabs_right") {
        // As in the tab menu: pinned tabs stay. With nothing to close the user is told why.
        size_t cur = tabs_.size();
        for (size_t i = 0; i < tabs_.size(); ++i) if (tabs_[i].get() == current_tab_) { cur = i; break; }
        if (cur >= tabs_.size()) return;
        const bool right = id == "close_tabs_right";
        const auto doomed = right ? chrome::close_right_slots(pinned_flags(), cur) : chrome::close_others_slots(pinned_flags(), cur);
        if (!doomed.empty()) {
            if (right) close_tabs_to_the_right(current_tab_); else close_other_tabs(current_tab_);
        } else if (right ? cur + 1 < tabs_.size() : tabs_.size() > 1) show_status_toast("Only pinned tabs are left. They stay open.", 3000);
        else show_status_toast(right ? "There are no tabs to the right to close." : "There are no other tabs to close.", 3000);
    }
    else if (id == "copy_address" || id == "copy_clean_address") {
        const std::string url = current_tab_ ? current_tab_->uri : std::string();
        const copy_address::Copy copy = id == "copy_address" ? copy_address::plain(url) : copy_address::clean(url);
        copy_text_to_clipboard(copy.text);  // an empty text leaves the clipboard alone
        show_status_toast(copy.message, 3000);
    }
    else if (id == "reading_list") open_reading_list();
    else if (id == "notes") open_tab("perow://notes/", true);
    else if (id == "tabs_page") show_tabs_page(this, tabs_);
    else if (id == "recently_closed") open_tab("perow://recently-closed/", true);
    else if (id == "devtools") execute_command("devtools");
}

void BrowserApp::start_shortcut_recording(const std::string& action) {
    const keybinds::Action* a = keybinds::find_action(action);
    if (!a) return;
    kb_recording_ = action;
    tap_pending_.clear();
    show_status_toast(std::string("Press the new shortcut for \"") + a->label + "\" (Esc cancels). A quick tap on a single modifier such as Right Shift also works.", 10000);
}

void BrowserApp::finish_shortcut_recording(const std::string& combo) {
    const std::string action = kb_recording_;
    kb_recording_.clear();
    const std::string note = port::save_recorded_shortcut(action, combo, keymap_, UserConfig::data_root_dir());
    if (note.empty()) return;
    show_status_toast(note, 8000);
    reload_shortcuts_pages();
}

void BrowserApp::reload_shortcuts_pages() {
    for (const auto& t : tabs_) {
        if (t->uri.rfind("perow://settings", 0) == 0 && t->uri.find("tab=shortcuts") != std::string::npos)
            load_uri_in_tab(t.get(), "perow://settings/?tab=shortcuts");
    }
}

// ==================== TAB SWITCHER WITH PREVIEWS (Right Shift by default) ====================

// Preview for the tab switcher. A snapshot costs a full render of the page, so a plain tab switch only
// asks for one when the last is older than 5 s; opening the switcher forces one for the current tab.
void BrowserApp::capture_tab_thumb(BrowserTab* tab, bool force) {
    if (!tab || !tab->web_view) return;
    const auto now = std::chrono::steady_clock::now();
    if (!force && now - tab->last_thumb < std::chrono::seconds(5)) return;
    tab->last_thumb = now;
    struct Snap { BrowserApp* app; BrowserTab* tab; };
    webkit_web_view_get_snapshot(
        tab->web_view, WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_NONE, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Snap> snap(static_cast<Snap*>(d));
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            GError* err = nullptr;
            cairo_surface_t* surf = webkit_web_view_get_snapshot_finish(reinterpret_cast<WebKitWebView*>(src), res, &err);
            if (err) { g_error_free(err); return; }
            if (!surf) return;
            BrowserTab* tab = nullptr;
            for (auto& t : snap->app->tabs_) if (t.get() == snap->tab) tab = t.get();
            const int w = cairo_image_surface_get_width(surf), h = cairo_image_surface_get_height(surf);
            if (tab && w > 0 && h > 0) {
                // Scale on the cairo side so only the 260px thumbnail is ever copied into a pixbuf.
                const int tw = 260, th = std::min(170, std::max(1, h * tw / w));
                cairo_surface_t* small_surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tw, th);
                cairo_t* cr = cairo_create(small_surf);
                cairo_scale(cr, static_cast<double>(tw) / w, static_cast<double>(th) / h);
                cairo_set_source_surface(cr, surf, 0, 0);
                cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
                cairo_paint(cr);
                cairo_destroy(cr);
                GdkPixbuf* small = gdk_pixbuf_get_from_surface(small_surf, 0, 0, tw, th);
                cairo_surface_destroy(small_surf);
                if (small) {
                    if (tab->thumb) g_object_unref(tab->thumb);
                    tab->thumb = small;
                    snap->app->switcher_refresh_card(tab);
                    snap->app->hover_card_thumb_ready(tab);  // [tabs] A75
                }
            }
            cairo_surface_destroy(surf);
        },
        new Snap{this, tab});
}

void BrowserApp::switcher_refresh_card(BrowserTab* tab) {
    if (!switcher_win_) return;
    for (size_t i = 0; i < switcher_cards_.size() && i < switcher_images_.size(); ++i) {
        if (switcher_cards_[i].first == tab && tab->thumb)
            gtk_image_set_from_pixbuf(switcher_images_[i], tab->thumb);
    }
}

void BrowserApp::switcher_move(int delta) {
    if (switcher_cards_.empty()) return;
    const long n = static_cast<long>(switcher_cards_.size());
    long i = static_cast<long>(switcher_index_) + delta;
    i = ((i % n) + n) % n;
    gtk_style_context_remove_class(gtk_widget_get_style_context(switcher_cards_[switcher_index_].second), "switch-sel");
    switcher_index_ = static_cast<size_t>(i);
    gtk_style_context_add_class(gtk_widget_get_style_context(switcher_cards_[switcher_index_].second), "switch-sel");
    gtk_widget_grab_focus(switcher_cards_[switcher_index_].second);
}

void BrowserApp::close_tab_switcher(bool activate) {
    if (!switcher_win_) return;
    BrowserTab* pick = (activate && switcher_index_ < switcher_cards_.size()) ? switcher_cards_[switcher_index_].first : nullptr;
    GtkWidget* w = switcher_win_;
    switcher_win_ = nullptr;
    switcher_cards_.clear();
    switcher_images_.clear();
    gtk_widget_destroy(w);
    if (pick) { for (auto& t : tabs_) if (t.get() == pick) { select_tab(pick); break; } }
}

void BrowserApp::open_tab_switcher() {
    if (switcher_win_ || tabs_.empty()) return;
    capture_tab_thumb(current_tab_, true);
    switcher_win_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(switcher_win_, "tab-switcher");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(switcher_win_), "Tabs");
    gtk_window_set_decorated(reinterpret_cast<GtkWindow*>(switcher_win_), 0);
    gtk_window_set_skip_taskbar_hint(reinterpret_cast<GtkWindow*>(switcher_win_), 1);
    gtk_window_set_type_hint(reinterpret_cast<GtkWindow*>(switcher_win_), GDK_WINDOW_TYPE_HINT_DIALOG);
    gtk_window_set_transient_for(reinterpret_cast<GtkWindow*>(switcher_win_), reinterpret_cast<GtkWindow*>(window_));
    gtk_window_set_modal(reinterpret_cast<GtkWindow*>(switcher_win_), 1);
    gtk_window_set_position(reinterpret_cast<GtkWindow*>(switcher_win_), 4);
    horeyeus_signal_connect(switcher_win_, "key-press-event", reinterpret_cast<GCallback>(on_window_key_press), this);
    horeyeus_signal_connect(switcher_win_, "key-release-event", reinterpret_cast<GCallback>(on_window_key_release), this);

    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_add(reinterpret_cast<GtkContainer*>(switcher_win_), outer);
    GtkWidget* title = gtk_label_new(("TABS (" + std::to_string(tabs_.size()) + ")   Arrows/Tab move · Enter opens · Esc closes").c_str());
    gtk_widget_set_name(title, "switch-title");
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(title), 0.0f);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(outer), title, 0, 0, 0);
    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(reinterpret_cast<GtkGrid*>(grid), 10);
    gtk_grid_set_column_spacing(reinterpret_cast<GtkGrid*>(grid), 10);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(outer), grid, 1, 1, 0);

    struct Pick { BrowserApp* app; size_t index; };
    size_t i = 0;
    for (const auto& t : tabs_) {
        GtkWidget* card = gtk_button_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(card), "switch-card");
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        GtkWidget* img = t->thumb ? gtk_image_new_from_pixbuf(t->thumb) : gtk_image_new();
        gtk_widget_set_size_request(img, 260, 146);
        std::string label = t->custom_title.empty() ? t->title : t->custom_title;
        if (t->tor_enabled) label = "[TOR] " + label;
        else if (t->isolated) label = "[ISO] " + label;
        GtkWidget* lbl = gtk_label_new(label.c_str());
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 30);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), img, 0, 0, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), lbl, 0, 0, 0);
        gtk_container_add(reinterpret_cast<GtkContainer*>(card), box);
        g_signal_connect_data(card, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            auto* p = static_cast<Pick*>(d);
            p->app->switcher_index_ = p->index;
            p->app->close_tab_switcher(true);
        }), new Pick{this, i}, +[](gpointer d, void*) { delete static_cast<Pick*>(d); }, 0);
        gtk_grid_attach(reinterpret_cast<GtkGrid*>(grid), card, static_cast<gint>(i % 4), static_cast<gint>(i / 4), 1, 1);
        switcher_cards_.push_back({t.get(), card});
        switcher_images_.push_back(img);
        if (t.get() == current_tab_) switcher_index_ = i;
        ++i;
    }
    gtk_widget_show_all(switcher_win_);
    if (switcher_index_ >= switcher_cards_.size()) switcher_index_ = 0;
    // Start on the next tab so a tap + Enter flips between the two most recent tabs.
    switcher_move(switcher_cards_.size() > 1 ? 1 : 0);
}

// ==================== WINDOW AND TOOLBAR BUTTON CALLBACKS ====================
void BrowserApp::on_window_destroy(GtkWidget*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    {
        // Closing the window with tabs in it: they can come back together (Reopen closed window).
        std::vector<ClosedTab> win;
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        for (size_t i = 0; i < app->tabs_.size(); ++i) {
            const auto& t = app->tabs_[i];
            if (closed_tab_storable(t->uri, t->isolated, t->tor_enabled || app->config_.tor_whole_browser))
                win.push_back({t->uri, t->title == "New Tab" ? std::string() : t->title, t->pinned, static_cast<int>(i), now});
        }
        if (!win.empty()) g_closed_tabs.push_window(std::move(win));
        closed_tabs_save();  // [life] item 1: writes the list only while restore_tabs is on; otherwise removes the file at a clean exit
    }
    {
        std::vector<port::SavedTab> saved;  // never Tor or isolated tabs
        for (const auto& t : app->tabs_) if (!t->isolated && !t->tor_enabled && !t->udp) saved.push_back({life_session_address(t.get()), t->pinned});  // [life] A76: pending address of an unloaded tab
        port::save_open_session(app->config_, saved, UserConfig::data_root_dir());
        {   // [fix3] 4: the selected tab, as its position in the saved order (one extra line at the end of the file; no file, no line)
            std::vector<uitabs::SessionTabInfo> strip;
            for (const auto& t : app->tabs_)
                strip.push_back({t->tab_id, t->pinned, !t->isolated && !t->tor_enabled && !t->udp && port::reopenable_url(life_session_address(t.get()))});
            if (app->current_tab_)
                if (const auto at = fix3::selected_position(uitabs::session_order(strip), app->current_tab_->tab_id))
                    fix3::append_selected(port::open_tabs_path(UserConfig::data_root_dir()), *at);
        }
        app->tab_groups_save();  // [tabs] A55: groups only through the same path and under the same rules
    }
    app->life_recovery_end();  // [life] B92: a clean exit leaves no lock and no addresses
    if (app_alive_flag()) app_alive_flag()->store(false);
    if(app->toast_source_id_) {g_source_remove(app->toast_source_id_);app->toast_source_id_=0;}
    app->toast_bar_=nullptr;
    app->tab_dnd_reset();
    app->tab_drag_.active = false;
    app->tab_drag_.tab = nullptr;
    app->tab_slide_clear(nullptr);
    if(app->shutdown_timer_id_) {g_source_remove(app->shutdown_timer_id_);app->shutdown_timer_id_=0;}
    // [data] A59: a clean exit leaves no autosave behind unless the autosave is wanted (restore_tabs on; B92 may widen it).
    if (!ui_data::autosave_wanted(app->config_)) clear_autosaves(sessions_dir());
    // "Stay signed in": the cookies of the listed sites are stored; all others go with the per-run folder.
    gtk_kept::store(app->wdm_ ? webkit_website_data_manager_get_cookie_manager(app->wdm_) : nullptr, app->config_,
                    app->privacy_.saved_dir(), true);
    if (app->config_.clear_cookies_on_exit) kept_cookies::remove_saved_cookie_files(app->privacy_.saved_dir());
    app->tor_.stop_managed_tor();
    app->privacy_.shutdown_and_delete_cache();
    gtk_main_quit();
}

void BrowserApp::on_back_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (app->current_tab_ && app->current_tab_->web_view) {
        app->go_step_view_ = app->current_tab_->web_view;
        webkit_web_view_go_back(app->current_tab_->web_view);
    }
}

void BrowserApp::on_forward_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (app->current_tab_ && app->current_tab_->web_view) {
        app->go_step_view_ = app->current_tab_->web_view;
        webkit_web_view_go_forward(app->current_tab_->web_view);
    }
}

void BrowserApp::on_reload_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!app->current_tab_ || !app->current_tab_->web_view) return;
    if (app->page_is_loading_) webkit_web_view_stop_loading(app->current_tab_->web_view);
    else {
        app->go_step_view_ = app->current_tab_->web_view;
        // [keys] B82: Shift+click reloads without the cache
        guint mods = 0;
        if (gtk_get_current_event_state(&mods) && (mods & GDK_SHIFT_MASK)) webkit_web_view_reload_bypass_cache(app->current_tab_->web_view);
        else webkit_web_view_reload(app->current_tab_->web_view);
    }
}

void BrowserApp::on_home_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->navigate_active("perow://home/");
}

void BrowserApp::on_new_tab_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    app->open_tab(app->config_.new_tab_url(), true);
}

void BrowserApp::on_bookmark_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_bookmark_current_page();
}

void BrowserApp::on_bookmarks_open_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_tab("perow://bookmarks/", true);
}

void BrowserApp::on_iso_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_tab_isolation_mode();
}

void BrowserApp::on_tor_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_tor_whole_browser();
}

void BrowserApp::on_js_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_js_blocker();
}

void BrowserApp::on_scale_btn_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    int pct = static_cast<int>(std::round(app->config_.ui_scale * 100.0));
    double next = (pct < 100) ? 1.00 : (pct < 120) ? 1.25 : (pct < 145) ? 1.50 : 0.85;
    app->set_window_scale(next, true);
}

void BrowserApp::on_split_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_split_screen();
}

void BrowserApp::on_settings_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_settings("general");
}

void BrowserApp::on_downloads_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_downloads_page();
}

void BrowserApp::on_share_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->share_current_url();
}

void BrowserApp::on_menu_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_three_dots_menu();
}

void BrowserApp::on_extensions_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->open_extensions_popover();
}

// ==================== DOWNLOADS ====================
void BrowserApp::on_download_started(WebKitWebContext* from_ctx, WebKitDownload* download, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!app || !download) return;
    DownloadItemInfo item;
    item.id = app->next_download_id_++;
    if (from_ctx != app->web_ctx_) g_download_private.insert(item.id);
    if (WebKitURIRequest* req = webkit_download_get_request(download)) {
        const gchar* u = webkit_uri_request_get_uri(req);
        if (u) item.url = u;
    }
    item.filename = "perow-download";
    item.status = "downloading";
    item.progress = 0.0;
    app->downloads_.push_back(item);
    app->active_downloads_.push_back({item.id, download});
    app->update_downloads_button();
    if (g_downloads_push) g_downloads_push(true);
    // [fix] item 4: the "Downloading to ..." toast is shown from decide-destination, once the destination is known.

    struct DlCtx {
        BrowserApp* app;
        uint64_t id;
        std::shared_ptr<std::atomic<bool>> alive;
    };
    const auto alive = app_alive_flag();

    g_signal_connect_data(
        download, "decide-destination",
        reinterpret_cast<GCallback>(+[](WebKitDownload* dl, const gchar* suggested, gpointer d) -> gboolean {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return 0;
            // [sugg] B54: the suggested name keeps letters of every alphabet; "../", device names and control characters are made safe.
            fs::path dest = sugg_safe_download_path(c->app->config_.download_folder(platform::downloads_dir()), suggested ? suggested : "");
            if (c->app->config_.ask_download_location) {
                // Ask where to save: a modal save dialog, started in the download folder with the suggested name.
                GtkFileChooserNative* dlg = gtk_file_chooser_native_new("Save download", reinterpret_cast<GtkWindow*>(c->app->window_),
                                                                        1 /* GTK_FILE_CHOOSER_ACTION_SAVE */, "_Save", "_Cancel");
                auto* chooser = reinterpret_cast<GtkFileChooser*>(dlg);
                gtk_file_chooser_set_do_overwrite_confirmation(chooser, 1);
                gtk_file_chooser_set_current_folder(chooser, dest.parent_path().string().c_str());
                gtk_file_chooser_set_current_name(chooser, dest.filename().string().c_str());
                std::string picked;
                if (gtk_native_dialog_run(reinterpret_cast<GtkNativeDialog*>(dlg)) == -3 /* GTK_RESPONSE_ACCEPT */) {
                    if (gchar* n = gtk_file_chooser_get_filename(chooser)) { picked = n; g_free(n); }
                }
                g_object_unref(dlg);
                if (picked.empty()) {
                    // [fix] item 4: the row and the toast carry the suggested file name, not the placeholder
                    const std::string sugg_name = fs::path(suggested ? suggested : "").filename().string();
                    for (auto& entry : c->app->downloads_) if (entry.id == c->id) { entry.status = "canceled"; if (!sugg_name.empty()) entry.filename = sugg_name; break; }
                    webkit_download_cancel(dl);
                    return 1;
                }
                dest = fs::path(picked);
            }
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    entry.filename = dest.filename().string();
                    entry.dest_path = dest.string();
                    break;
                }
            }
            webkit_download_set_allow_overwrite(dl, 1);
            webkit_download_set_destination(dl, path_to_file_uri(dest).c_str());
            c->app->show_status_toast("Downloading to " + dest.parent_path().string() + "...", 3500);  // [fix] item 4: after the destination is chosen
            {
                // [save] download defects: the row was built with the placeholder name and an empty path, and the page only
                // patches the badge and bar of an existing row. Mark this row stale (the page then rebuilds it) and push.
                const std::string stale = "document.querySelectorAll('#dl-list [data-dl]').forEach(function(r){if(r.dataset.id==='" +
                                          std::to_string(c->id) + "')delete r.dataset.js;});";
                for (const auto& t : c->app->tabs_)
                    if (t->web_view && t->uri.rfind("perow://downloads", 0) == 0)
                        webkit_web_view_evaluate_javascript(t->web_view, stale.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                if (g_downloads_push) g_downloads_push(true);
            }
            return 1;
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);

    g_signal_connect_data(
        download, "notify::estimated-progress",
        reinterpret_cast<GCallback>(+[](WebKitDownload* dl, void*, gpointer d) {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return;
            double p = webkit_download_get_estimated_progress(dl);
            guint64 bytes = webkit_download_get_received_data_length(dl);
            {
                DownloadLive& live = g_download_live[c->id];
                if (WebKitURIResponse* resp = webkit_download_get_response(dl)) live.total = webkit_uri_response_get_content_length(resp);
                if (live.total == 0 && p > 0.01 && p < 1.0) live.total = static_cast<uint64_t>(static_cast<double>(bytes) / p);
                const gint64 now_us = g_get_monotonic_time();
                auto& smp = g_download_sample[c->id];
                if (smp.first == 0) smp = {now_us, bytes};
                else if (now_us - smp.first >= 500000) {
                    const double inst = static_cast<double>(bytes - smp.second) * 1e6 / static_cast<double>(now_us - smp.first);
                    live.speed = live.speed > 0 ? live.speed * 0.6 + inst * 0.4 : inst;
                    smp = {now_us, bytes};
                }
            }
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    entry.progress = p;
                    entry.bytes = bytes;
                    break;
                }
            }
            if (g_downloads_push) g_downloads_push(false);
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);

    g_signal_connect_data(
        download, "failed",
        reinterpret_cast<GCallback>(+[](WebKitDownload*, GError* err, gpointer d) {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return;
            std::string name = "download";
            bool canceled = false;
            download_live_forget(c->id);
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    canceled = entry.status == "canceled";
                    if (!canceled) entry.status = std::string("failed: ") + (err ? port::download_failure_reason(g_quark_to_string(err->domain), err->code, err->message ? err->message : "") : "Download failed");
                    name = entry.filename;
                    break;
                }
            }
            c->app->active_downloads_.erase(
                std::remove_if(c->app->active_downloads_.begin(), c->app->active_downloads_.end(),
                               [&](const ActiveDownload& a) { return a.id == c->id; }),
                c->app->active_downloads_.end());
            c->app->update_downloads_button();
            if (g_downloads_push) g_downloads_push(true);
            c->app->show_status_toast((canceled ? "Download cancelled: " : "DOWNLOAD FAILED: ") + name, 6000);  // [fix] item 4
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);

    g_signal_connect_data(
        download, "finished",
        reinterpret_cast<GCallback>(+[](WebKitDownload* dl, gpointer d) {
            auto* c = static_cast<DlCtx*>(d);
            if (!c || !c->alive || !c->alive->load()) return;
            std::string name = "download";
            std::string dest;
            download_live_forget(c->id);
            bool completed = false;  // "finished" also follows a failure or a cancel
            for (auto& entry : c->app->downloads_) {
                if (entry.id == c->id) {
                    if (entry.status == "downloading") {
                        entry.status = "completed";
                        entry.progress = 1.0;
                    }
                    completed = entry.status == "completed";
                    entry.bytes = webkit_download_get_received_data_length(dl);
                    name = entry.filename;
                    dest = entry.dest_path;
                    break;
                }
            }
            c->app->active_downloads_.erase(
                std::remove_if(c->app->active_downloads_.begin(), c->app->active_downloads_.end(),
                               [&](const ActiveDownload& a) { return a.id == c->id; }),
                c->app->active_downloads_.end());
            c->app->update_downloads_button();
            if (g_downloads_push) g_downloads_push(true);
            // [gaps] B91: the toast gets an "Open" button; the same safe open as the notification button (see gaps_open_download)
            if (completed && !dest.empty()) {
                BrowserApp* tapp = c->app;
                const std::string tdest = dest;
                tapp->show_status_toast_action("DOWNLOADED: " + tdest, "Open", [tapp, tdest]() { gaps_open_download(tapp, tdest, false); }, 7000);
            } else if (completed) c->app->show_status_toast("DOWNLOADED: " + name, 7000);
            if (completed && c->app->window_ && !gtk_window_is_active(reinterpret_cast<GtkWindow*>(c->app->window_))) {
                // [save] B91: a desktop notification (file name only) while the window is not focused. A download of an isolated or
                // Tor tab only flags the window; so does a missing notification service. A click presents the window.
                BrowserApp* app = c->app;
                auto flag = [app]() { notice_window_if_unfocused(app->window_); };
                std::vector<NoticeAction> actions;
                if (!dest.empty()) {
                    actions.push_back({"open", "Open", [app, dest]() { gaps_open_download(app, dest, false); }});  // [gaps] B91
                    actions.push_back({"folder", "Show in folder", [app, dest]() { gaps_open_download(app, dest, true); }});
                }
                if (g_download_private.count(c->id)) flag();
                else desktop_notify(download_notice_text(name),
                                    [app]() { gtk_window_present(reinterpret_cast<GtkWindow*>(app->window_)); }, flag, actions);
            }
        }),
        new DlCtx{app, item.id, alive}, +[](gpointer d, void*) { delete static_cast<DlCtx*>(d); }, 0);
}

// ==================== POP-UP WINDOWS ====================
GtkWidget* BrowserApp::on_create_popup(WebKitWebView* view, WebKitNavigationAction* action, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    {
        // [data] B50: "Open all in tabs" on the bookmarks page calls window.open once per bookmark. Those become background tabs
        // of this window (no pop-up windows, not subject to the pop-up setting); web and file addresses only, 50 per click.
        const gchar* opener = webkit_web_view_get_uri(view);
        if (opener && ui_data::is_bookmarks_page_uri(opener)) {
            std::string want;
            if (action) {
                WebKitURIRequest* r = webkit_navigation_action_get_request(action);
                if (r && webkit_uri_request_get_uri(r)) want = webkit_uri_request_get_uri(r);
            }
            static ui_data::OpenAllBurst burst;
            if (ui_data::open_all_address_ok(want) && burst.allow(g_get_monotonic_time() / 1000)) app->open_tab(want, false);
            return nullptr;  // no new window either way
        }
    }
    bool popups_ok = app->config_.allow_popups;
    {
        // A site with its own pop-up choice (Site settings) wins over the global switch; isolated and Tor tabs never have one.
        for (const auto& t : app->tabs_) {
            if (t->web_view != view || t->isolated || t->tor_enabled || app->config_.tor_whole_browser) continue;
            const gchar* ou = webkit_web_view_get_uri(view);
            const std::string h = ou ? SitePrefs::host_of(ou) : std::string();
            const Perm p = h.empty() ? Perm::Ask : g_site_prefs.permission(h, "popups");
            if (p == Perm::Allow) popups_ok = true;
            else if (p == Perm::Block) popups_ok = false;
        }
    }
    if (!popups_ok) {
        app->show_status_toast("POP-UP BLOCKED (change it for this site in Site settings, or in Settings)");
        return nullptr;
    }
    WebKitWebView* popup_wv = reinterpret_cast<WebKitWebView*>(
        g_object_new(webkit_web_view_get_type(), "related-view", view, nullptr));
    WebKitSettings* st = webkit_web_view_get_settings(popup_wv);
    if (st) {
        app->apply_media_settings(st);
        webkit_settings_set_user_agent(st, app->build_user_agent().c_str());
        webkit_settings_set_javascript_can_open_windows_automatically(st, 1);
        webkit_settings_set_enable_javascript(st, app->config_.js_blocker_enabled ? 0 : 1);
    }
    GtkWidget* pwin = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_widget_set_name(pwin, "horeyeus-window");
    gtk_window_set_title(reinterpret_cast<GtkWindow*>(pwin), "PEROW POP-UP");
    gtk_window_set_default_size(reinterpret_cast<GtkWindow*>(pwin), 860, 620);

    GtkWidget* pbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(reinterpret_cast<GtkContainer*>(pwin), pbox);
    GtkWidget* pbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_name(pbar, "home-bar");
    std::string req_uri;
    if (action) {
        WebKitURIRequest* r = webkit_navigation_action_get_request(action);
        if (r && webkit_uri_request_get_uri(r)) req_uri = webkit_uri_request_get_uri(r);
    }
    GtkWidget* purl = gtk_label_new(req_uri.empty() ? "POP-UP WINDOW" : req_uri.c_str());
    gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(purl), 3);
    gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(purl), 0.0f);
    GtkWidget* dock_btn = gtk_button_new_with_label("OPEN IN TAB");
    gtk_style_context_add_class(gtk_widget_get_style_context(dock_btn), "plain-btn");
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(pbar), purl, 1, 1, 4);
    gtk_box_pack_end(reinterpret_cast<GtkBox*>(pbar), dock_btn, 0, 0, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(pbox), pbar, 0, 1, 0);
    gtk_box_pack_start(reinterpret_cast<GtkBox*>(pbox), reinterpret_cast<GtkWidget*>(popup_wv), 1, 1, 0);

    struct PopupData { BrowserApp* app; GtkWidget* win; GtkWidget* bar; WebKitWebView* wv; GtkWidget* url_lbl; };
    auto* pd = new PopupData{app, pwin, pbar, popup_wv, purl};
    horeyeus_signal_connect(popup_wv, "enter-fullscreen", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) -> gboolean {
        auto* p = static_cast<PopupData*>(d);
        if (p->bar) gtk_widget_hide(p->bar);
        gtk_window_fullscreen(reinterpret_cast<GtkWindow*>(p->win));
        return 0;
    }), pd);
    horeyeus_signal_connect(popup_wv, "leave-fullscreen", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) -> gboolean {
        auto* p = static_cast<PopupData*>(d);
        gtk_window_unfullscreen(reinterpret_cast<GtkWindow*>(p->win));
        if (p->bar) gtk_widget_show(p->bar);
        return 0;
    }), pd);
    horeyeus_signal_connect(dock_btn, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
        auto* p = static_cast<PopupData*>(d);
        const gchar* u = webkit_web_view_get_uri(p->wv);
        if (u && *u) p->app->open_tab(u, true);
        gtk_widget_destroy(p->win);
    }), pd);
    horeyeus_signal_connect(popup_wv, "ready-to-show", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) {
        gtk_widget_show_all(static_cast<PopupData*>(d)->win);
    }), pd);
    horeyeus_signal_connect(popup_wv, "close", reinterpret_cast<GCallback>(+[](WebKitWebView*, gpointer d) {
        gtk_widget_destroy(static_cast<PopupData*>(d)->win);
    }), pd);
    horeyeus_signal_connect(popup_wv, "notify::title", reinterpret_cast<GCallback>(+[](GObject* obj, void*, gpointer d) {
        auto* p = static_cast<PopupData*>(d);
        const gchar* t = webkit_web_view_get_title(reinterpret_cast<WebKitWebView*>(obj));
        if (t && *t) gtk_window_set_title(reinterpret_cast<GtkWindow*>(p->win), (std::string(t) + " — PEROW POP-UP").c_str());
        const gchar* u = webkit_web_view_get_uri(reinterpret_cast<WebKitWebView*>(obj));
        if (u && *u) gtk_label_set_text(reinterpret_cast<GtkLabel*>(p->url_lbl), u);
    }), pd);
    g_signal_connect_data(pwin, "destroy", reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer) {}),
                          pd, +[](gpointer d, void*) { delete static_cast<PopupData*>(d); }, 0);
    gtk_widget_show_all(pwin);
    return reinterpret_cast<GtkWidget*>(popup_wv);
}

// ==================== ADDRESS BAR, SUGGESTIONS, COMMAND AND FIND CALLBACKS ====================
void BrowserApp::on_privacy_btn_clicked(GtkButton*, gpointer data) {
    static_cast<BrowserApp*>(data)->toggle_privacy_panel();
}

void BrowserApp::on_cmd_btn_clicked(GtkButton*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (gtk_widget_is_visible(app->cmd_bar_)) app->close_command_prompt();
    else app->open_command_prompt();
}

void BrowserApp::on_url_activate(GtkEntry* entry, gpointer data) {
    const gchar* txt = gtk_entry_get_text(entry);
    static_cast<BrowserApp*>(data)->navigate_typed(txt ? txt : "");
}

// Typing in the address bar: past searches, visited pages, bookmarks and recommended searches in one ranked list
// (suggest_combined in history_suggest.hpp, same rule as the start page), shown in a themed popover under the entry.
// Text the browser sets itself (the entry is not focused then) shows nothing.
void BrowserApp::on_url_changed(GtkEntry* entry, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    // [sugg] B93: an inline completion we insert ourselves is not a user edit; remember the text before every change.
    if (g_sugg.setting) return;
    const std::string sugg_prev = g_sugg.prev_text;
    {
        const gchar* t0 = gtk_entry_get_text(entry);
        g_sugg.prev_text = t0 ? t0 : "";
    }
    if (g_sugg.prev_text != g_sugg.completed_full) g_sugg.completed_full.clear();
    if (!app->url_suggest_pop_) return;
    if (app->url_suggest_quiet_ || !gtk_widget_has_focus(reinterpret_cast<GtkWidget*>(entry))) { app->url_suggest_hide(); return; }
    const gchar* txt = gtk_entry_get_text(entry);
    const std::string typed = txt ? txt : "";
    // [sugg] B93: complete the typed host as a SELECTED suffix, decided once the entry has settled (cursor and selection
    // are only right after the change). Only plain typing at the end; never while deleting, pasting, or in a Tor/isolated tab.
    {
        struct InlineMsg { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; unsigned long long gen; std::string prev, now; };
        const unsigned long long igen = ++g_sugg.idle_gen;
        if (sugg_is_typing_append(sugg_prev, typed))
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<InlineMsg> m(static_cast<InlineMsg*>(d));
                if (!m->alive || !m->alive->load()) return 0;
                BrowserApp* a = m->app;
                if (m->gen != g_sugg.idle_gen || !a->url_entry_ || !gtk_widget_has_focus(a->url_entry_) || a->url_suggest_sel_ >= 0) return 0;
                const gchar* now = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(a->url_entry_));
                if (m->now != (now ? now : "")) return 0;  // the text moved on
                auto* ed = reinterpret_cast<GtkEditable*>(a->url_entry_);
                gint st = 0, en = 0;
                const bool has_sel = gtk_editable_get_selection_bounds(ed, &st, &en) != 0;
                const gint chars = static_cast<gint>(sugg_codepoints(m->now));
                const bool at_end = gtk_editable_get_position(ed) == chars;
                const bool priv = a->current_tab_ && (a->current_tab_->tor_enabled || a->current_tab_->isolated);
                const std::string tail = sugg_inline_tail(m->prev, m->now, priv, a->config_.tor_whole_browser, at_end, has_sel,
                                                          sugg_visit_counts(a->privacy_.history()));
                if (tail.empty()) return 0;
                g_sugg.setting = true;
                gint pos = chars;
                gtk_editable_insert_text(ed, tail.c_str(), -1, &pos);
                gtk_editable_select_region(ed, chars, -1);  // selected: typing on replaces it, Backspace removes it
                g_sugg.setting = false;
                g_sugg.prev_text = m->now + tail;
                g_sugg.completed_full = g_sugg.prev_text;
                g_sugg.completed_typed_chars = static_cast<size_t>(chars);
                return 0;
            }, new InlineMsg{app, app_alive_flag(), igen, sugg_prev, typed});
    }
    std::vector<SuggestBookmark> marks;
    for (const auto& b : app->bookmarks_.page_bookmarks()) marks.push_back(SuggestBookmark{b.url, b.title});
    std::vector<Suggestion> rows = suggest_combined(app->privacy_.history(), marks, typed, 8);
    if (const auto hint = keyword_hint(parse_keywords(app->config_.search_keywords), typed))
        rows.insert(rows.begin(), Suggestion{SuggestKind::Recommended, *hint, typed});  // opening it expands the keyword
    if (rows.empty()) app->url_suggest_hide();
    else app->url_suggest_show(rows);
    app->url_suggest_local_ = rows;
    const unsigned long long gen = ++app->url_suggest_gen_;
    // Live suggestions from the search provider (setting on, never in Tor mode): fetched off the UI thread and
    // merged in only if this is still the newest text, the entry still has focus and no row is highlighted.
    const bool priv_tab = app->current_tab_ && (app->current_tab_->tor_enabled || app->current_tab_->isolated);
    if (!web_suggest_wanted(app->config_, typed, app->current_tab_ && app->current_tab_->tor_enabled) ||
        !should_query_web_suggest(typed, priv_tab)) return;
    struct WebMsg { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; unsigned long long gen; std::string typed; std::vector<std::string> web; };
    auto alive = app_alive_flag();
    const std::string engine = app->config_.search_engine;
    std::thread([app, alive, gen, typed, engine]() {
        std::vector<std::string> web = fetch_web_suggestions(engine, typed, 8);
        if (web.empty()) return;
        g_idle_add(+[](gpointer d) -> gboolean {
            std::unique_ptr<WebMsg> m(static_cast<WebMsg*>(d));
            if (!m->alive || !m->alive->load()) return 0;
            BrowserApp* a = m->app;
            if (m->gen != a->url_suggest_gen_ || a->url_suggest_quiet_ || a->url_suggest_sel_ >= 0 || !a->url_entry_ ||
                !gtk_widget_has_focus(a->url_entry_)) return 0;
            if (m->typed != sugg_typed_text(a->url_entry_)) return 0;  // [sugg] the typed part, without a selected completion
            if (!web_suggest_wanted(a->config_, m->typed, a->current_tab_ && a->current_tab_->tor_enabled) ||
                !should_query_web_suggest(m->typed, a->current_tab_ && (a->current_tab_->tor_enabled || a->current_tab_->isolated))) return 0;
            const std::vector<Suggestion> merged = suggest_merge_web(a->url_suggest_local_, m->web, m->typed, 8);
            if (!merged.empty()) a->url_suggest_show(merged, false);  // no fade replay: rows must not flicker per key
            return 0;
        }, new WebMsg{app, alive, gen, typed, std::move(web)});
    }).detach();
}

void BrowserApp::url_suggest_hide() {
    url_suggest_sel_ = -1;
    ++url_suggest_gen_;  // a web answer still on its way must not reopen the list
    if (!url_suggest_pop_ || !gtk_widget_is_visible(url_suggest_pop_)) return;
    if (suggest_animated()) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(url_suggest_pop_));
    else gtk_widget_hide(url_suggest_pop_);  // no popover transition
}

bool BrowserApp::suggest_animated() const { return config_.suggestion_animation_enabled && animations_enabled(); }

void BrowserApp::url_suggest_show(const std::vector<Suggestion>& rows, bool animate_rows) {
    if (!url_suggest_pop_ || !url_suggest_box_) return;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(url_suggest_box_));
    for (GList* l = kids; l; l = l->next) gtk_widget_destroy(static_cast<GtkWidget*>(l->data));
    g_list_free(kids);
    url_suggest_values_.clear();
    url_suggest_sel_ = -1;
    {
        // [sugg] B63: a page that is already open in another tab shows "Switch to tab" and activates that tab. Tor and
        // isolated tabs are never a target and the current tab is not offered to itself.
        std::vector<std::string> vals, open_urls;
        std::vector<bool> ok;
        for (const Suggestion& s : rows) {
            vals.push_back(s.value);
            ok.push_back((s.kind == SuggestKind::Page || s.kind == SuggestKind::Bookmark) && is_history_web_url(s.value));
        }
        if (!config_.tor_whole_browser)
            for (const auto& t : tabs_) if (t.get() != current_tab_ && !t->tor_enabled && !t->isolated && !t->uri.empty()) open_urls.push_back(t->uri);
        g_sugg.switch_rows = sugg_switch_rows(vals, ok, open_urls);
    }
    struct Pick { BrowserApp* app; size_t index; };
    for (size_t i = 0; i < rows.size(); ++i) {
        const Suggestion& s = rows[i];
        url_suggest_values_.push_back(s.value);
        // Visited pages show their full link; a titled bookmark shows its title followed by the full link.
        std::string text = s.label;
        if (s.kind == SuggestKind::Page && is_history_web_url(s.value)) text = s.value;
        else if (s.kind == SuggestKind::Bookmark && is_history_web_url(s.value) && s.label != s.value)
            text = s.label + "  \xE2\x80\x94  " + s.value;
        const char* icon = s.kind == SuggestKind::Past ? "clock" : s.kind == SuggestKind::Page ? "globe"
                           : s.kind == SuggestKind::Bookmark ? "star" : "search";
        const char* kind = s.kind == SuggestKind::Past ? "Past search" : s.kind == SuggestKind::Page ? "Page"
                           : s.kind == SuggestKind::Bookmark ? "Bookmark" : "Suggested";
        if (i < g_sugg.switch_rows.size() && g_sugg.switch_rows[i]) kind = "Switch to tab";  // [sugg] B63
        GtkWidget* b = gtk_button_new();
        gtk_widget_set_can_focus(b, 0);  // a click must not pull the keyboard out of the entry
        gtk_widget_set_focus_on_click(b, 0);
        GtkStyleContext* bctx = gtk_widget_get_style_context(b);
        gtk_style_context_add_class(bctx, "menu-row");
        gtk_style_context_add_class(bctx, "suggest-row");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        // A bookmark whose site has a cached icon shows it instead of the star.
        GtkWidget* ic = s.kind == SuggestKind::Bookmark
            ? favicon_image(bookmark_icon_root(), favicon_cache::host_of(s.value), static_cast<int>(std::lround(18 * std::clamp(config_.ui_scale, 0.75, 2.0))))
            : nullptr;
        if (!ic) ic = gtk_icons::make(icon, false, 18);
        gtk_style_context_add_class(gtk_widget_get_style_context(ic), "icon-sm");
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), ic, 0, 0, 0);
        GtkWidget* lbl = gtk_label_new(text.c_str());
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);  // end
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 10);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 1, 1, 0);
        GtkWidget* kl = gtk_label_new(kind);
        gtk_style_context_add_class(gtk_widget_get_style_context(kl), "menu-key");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(kl), 1.0f);
        gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), kl, 0, 0, 0);
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            auto* p = static_cast<Pick*>(d);
            p->app->url_suggest_pick(p->index);
        }), new Pick{this, i}, +[](gpointer d, void*) { delete static_cast<Pick*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(url_suggest_box_), b, 0, 1, 0);
    }
    // As wide as the entry (popover padding 4px + border 1px on each side, see build_theme_css).
    const gint w = gtk_widget_get_allocated_width(url_entry_);
    gtk_widget_set_size_request(url_suggest_box_, w > 260 ? w - 10 : 250, -1);
    // Animated (setting on, motion allowed): rows start see-through (.suggest-new) and fade in over 160ms once
    // the class drops after the first frame; the popover itself uses GTK's popup transition. Otherwise instant.
    const bool animate = animate_rows && suggest_animated();
    if (animate) {
        GList* rows_now = gtk_container_get_children(reinterpret_cast<GtkContainer*>(url_suggest_box_));
        for (GList* l = rows_now; l; l = l->next)
            gtk_style_context_add_class(gtk_widget_get_style_context(static_cast<GtkWidget*>(l->data)), "suggest-new");
        g_list_free(rows_now);
    }
    gtk_widget_show_all(url_suggest_box_);
    if (animate) {
        gtk_popover_popup(reinterpret_cast<GtkPopover*>(url_suggest_pop_));
        g_object_ref(url_suggest_box_);
        g_idle_add(+[](gpointer d) -> gboolean {
            auto* box = static_cast<GtkWidget*>(d);
            GList* rows_now = gtk_container_get_children(reinterpret_cast<GtkContainer*>(box));
            for (GList* l = rows_now; l; l = l->next)
                gtk_style_context_remove_class(gtk_widget_get_style_context(static_cast<GtkWidget*>(l->data)), "suggest-new");
            g_list_free(rows_now);
            g_object_unref(box);
            return 0;
        }, url_suggest_box_);
    } else {
        gtk_widget_show(url_suggest_pop_);
    }
}

void BrowserApp::url_suggest_select(int index) {
    if (!url_suggest_box_) return;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(url_suggest_box_));
    int i = 0;
    for (GList* l = kids; l; l = l->next, ++i) {
        GtkStyleContext* ctx = gtk_widget_get_style_context(static_cast<GtkWidget*>(l->data));
        if (i == index) gtk_style_context_add_class(ctx, "suggest-sel");
        else gtk_style_context_remove_class(ctx, "suggest-sel");
    }
    g_list_free(kids);
    url_suggest_sel_ = index;
}

void BrowserApp::url_suggest_pick(size_t index) {
    if (index >= url_suggest_values_.size()) return;
    const std::string target = url_suggest_values_[index];  // copy: the rows are rebuilt while navigating
    url_suggest_hide();
    if (index < g_sugg.switch_rows.size() && g_sugg.switch_rows[index]) {
        // [sugg] B63: "Switch to tab" row: activate the open tab; if it is gone by now, open the page as usual.
        if (BrowserTab* t = sugg_switch_target(target)) {
            url_suggest_quiet_ = true;  // select_tab writes the tab's address into the entry
            select_tab(t);
            url_suggest_quiet_ = false;
            return;
        }
    }
    url_suggest_quiet_ = true;
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(url_entry_), target.c_str());
    url_suggest_quiet_ = false;
    navigate_typed(target);
}

// Up/Down move the highlighted row, Enter opens it (or the typed text when none is highlighted), Escape closes.
// Only while the popover is showing; everything else stays with the entry.
gboolean BrowserApp::on_url_key_press(GtkWidget*, GdkEvent* event, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    {
        // [keys] B40 / B41: Ctrl+Enter completes "word" to https://www.word.com; Alt+Enter opens the typed address or
        // search in a new foreground tab. Plain Enter is the entry's own "activate".
        guint kv = 0, st = 0;
        gdk_event_get_keyval(event, &kv);
        gdk_event_get_state(event, &st);
        const bool ctrl_only = (st & GDK_CONTROL_MASK) && !(st & GDK_MOD1_MASK);
        const bool alt_only = (st & GDK_MOD1_MASK) && !(st & GDK_CONTROL_MASK);
        if ((kv == GDK_KEY_Return || kv == GDK_KEY_KP_Enter) && (ctrl_only || alt_only)) {
            const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->url_entry_));
            std::string text = t ? t : "";
            if (ctrl_only) {
                const std::string done = complete_dotcom(text);
                if (!done.empty()) text = done;
                app->url_suggest_hide();
                app->navigate_typed(text);
            } else if (!text.empty()) {
                app->url_suggest_hide();
                app->open_tab(app->config_.new_tab_url(), true);  // the new tab is the current one when it loads the text
                app->navigate_typed(text);
            }
            return 1;
        }
    }
    if (!app->url_suggest_pop_ || !gtk_widget_is_visible(app->url_suggest_pop_) || app->url_suggest_values_.empty()) return 0;
    guint keyval = 0, state = 0;
    gdk_event_get_keyval(event, &keyval);
    gdk_event_get_state(event, &state);
    if (state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return 0;
    const int n = static_cast<int>(app->url_suggest_values_.size());
    if (keyval == GDK_KEY_Down) {
        app->url_suggest_select(app->url_suggest_sel_ < 0 ? 0 : (app->url_suggest_sel_ + 1) % n);
        return 1;
    }
    if (keyval == GDK_KEY_Up) {
        app->url_suggest_select(app->url_suggest_sel_ <= 0 ? n - 1 : app->url_suggest_sel_ - 1);
        return 1;
    }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        if (app->url_suggest_sel_ >= 0) { app->url_suggest_pick(static_cast<size_t>(app->url_suggest_sel_)); return 1; }
        app->url_suggest_hide();  // the typed text is opened by the entry's "activate"
        return 0;
    }
    if (keyval == GDK_KEY_Escape) { app->url_suggest_hide(); return 1; }
    return 0;
}

gboolean BrowserApp::on_url_focus_out(GtkWidget*, GdkEvent*, gpointer data) {
    static_cast<BrowserApp*>(data)->url_suggest_hide();
    return 0;
}

// ==================== QUICK FIND PALETTE (Ctrl+K) ====================
// One entry, one list: open tabs, browser actions, bookmarks, visited pages and a web search. The matching and
// ranking is command_palette.hpp (no GTK, unit-tested); this part builds the rows and the popover. The popover is
// modal, so a click outside closes it and the keyboard stays in the entry (on_window_key_press hands every key to
// palette_key first and starts no browser shortcut while it is open).

namespace {

// Icon of a browser action in the palette; unknown ids get the generic "terminal" glyph.
const char* palette_action_icon(const std::string& id) {
    static const std::map<std::string, const char*> icons = {
        {"tab_switcher", "layout-grid"}, {"new_tab", "plus"}, {"new_window", "plus"}, {"move_tab_right", "arrow-right"}, {"move_tab_left", "arrow-left"},
        {"new_iso_tab", "shield"}, {"new_tor_tab", "globe"},
        {"reopen_tab", "rotate-cw"}, {"reopen_window", "rotate-cw"}, {"close_tab", "x"}, {"next_tab", "arrow-right"}, {"prev_tab", "arrow-left"},
        {"focus_url", "search"}, {"reload", "rotate-cw"}, {"back", "arrow-left"}, {"forward", "arrow-right"},
        {"find", "search"}, {"find_next", "search"}, {"find_prev", "search"}, {"bookmark", "bookmark"}, {"downloads", "download"}, {"clear_data", "trash"}, {"view_source", "code"}, {"history", "clock"},
        {"mute", "volume-x"}, {"print", "printer"}, {"settings", "sliders"}, {"menu", "ellipsis-vertical"},
        {"split", "layout-grid"}, {"ai_panel", "sparkles"}, {"zoom_in", "zoom-in"}, {"zoom_out", "zoom-in"}, {"zoom_reset", "zoom-in"},
        {"fullscreen", "layout-grid"}, {"devtools", "terminal"}, {"home", "house"}, {"open_file", "file-text"},
        {"duplicate_tab", "copy"}, {"close_other_tabs", "x"}, {"close_tabs_right", "x"}, {"tabs_page", "layout-grid"},
        {"recently_closed", "clock"}, {"reader", "book-open"}, {"page_info", "shield"}, {"copy_address", "copy"},
        {"copy_clean_address", "copy"}, {"bookmarks_page", "bookmark"}, {"reading_list", "book-open"}, {"notes", "file-text"}};
    auto it = icons.find(id);
    return it == icons.end() ? "terminal" : it->second;
}

// The website icon of a tab at 18px, or nullptr when the tab has none (the caller then uses the globe).
GtkWidget* palette_favicon(const BrowserTab* tab, GtkWidget* scale_ref) {
    if (!tab || !tab->web_view || tab->icon_host.empty()) return nullptr;
    cairo_surface_t* src = webkit_web_view_get_favicon(tab->web_view);  // WebKit's: never destroyed here
    const int w = src ? cairo_image_surface_get_width(src) : 0, h = src ? cairo_image_surface_get_height(src) : 0;
    if (w <= 0 || h <= 0) return nullptr;
    const int factor = std::max(1, static_cast<int>(gtk_widget_get_scale_factor(scale_ref)));
    const int side = 18 * factor;
    const double k = static_cast<double>(side) / std::max(w, h);
    cairo_surface_t* out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, side, side);
    cairo_t* cr = cairo_create(out);
    cairo_translate(cr, (side - w * k) / 2.0, (side - h * k) / 2.0);
    cairo_scale(cr, k, k);
    cairo_set_source_surface(cr, src, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_set_device_scale(out, factor, factor);
    GtkWidget* image = gtk_image_new();
    gtk_image_set_from_surface(reinterpret_cast<GtkImage*>(image), out);
    cairo_surface_destroy(out);
    return image;
}

// Address as shown in the list: no scheme, no "www.", no trailing slash (same as the address-bar suggestions).
std::string palette_pretty_url(const std::string& url) {
    if (!is_history_web_url(url)) return url;
    std::string t = suggest_url_key(url);
    if (!t.empty() && t.back() == '/') t.pop_back();
    return t.empty() ? url : t;
}

}  // namespace

bool BrowserApp::palette_open() const { return palette_pop_ && gtk_widget_is_visible(palette_pop_); }

void BrowserApp::toggle_palette() {
    if (palette_open()) { close_palette(); return; }
    if (!content_row_ || !window_) return;
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    if (!palette_pop_) {
        palette_pop_ = gtk_popover_new(content_row_);
        auto* pop = reinterpret_cast<GtkPopover*>(palette_pop_);
        GtkStyleContext* pctx = gtk_widget_get_style_context(palette_pop_);
        gtk_style_context_add_class(pctx, "menu-popover");
        gtk_style_context_add_class(pctx, "palette-popover");
        gtk_popover_set_position(pop, GTK_POS_BOTTOM);  // modal on purpose: a click outside closes it
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_container_add(reinterpret_cast<GtkContainer*>(palette_pop_), box);
        palette_entry_ = gtk_entry_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(palette_entry_), "palette-entry");
        gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(palette_entry_), "Find tabs, actions, bookmarks and history");
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), palette_entry_, 0, 0, 0);
        palette_hint_ = gtk_label_new("Prefix:  > actions    @ tabs    * bookmarks    # history");
        gtk_style_context_add_class(gtk_widget_get_style_context(palette_hint_), "palette-hint");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(palette_hint_), 0.0f);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), palette_hint_, 0, 0, 0);
        palette_scroll_ = gtk_scrolled_window_new(nullptr, nullptr);
        gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(palette_scroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        gtk_scrolled_window_set_propagate_natural_height(reinterpret_cast<GtkScrolledWindow*>(palette_scroll_), 1);
        palette_list_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_container_add(reinterpret_cast<GtkContainer*>(palette_scroll_), palette_list_);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), palette_scroll_, 1, 1, 0);
        horeyeus_signal_connect(palette_entry_, "changed", reinterpret_cast<GCallback>(+[](GtkEditable*, gpointer d) {
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            static_cast<BrowserApp*>(d)->palette_refill();
        }), this);
        horeyeus_signal_connect(palette_entry_, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
            if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
            guint keyval = 0, state = 0;
            gdk_event_get_keyval(ev, &keyval);
            gdk_event_get_state(ev, &state);
            return static_cast<BrowserApp*>(d)->palette_key(keyval, state) ? 1 : 0;
        }), this);
        gtk_widget_show_all(box);
        gtk_widget_set_no_show_all(palette_hint_, 1);
    }
    // Size: about 640px (times the interface scale), never wider than the window minus 32px.
    GtkAllocation area{};
    gtk_widget_get_allocation(content_row_, &area);
    const gint width = std::max<gint>(240, std::min<gint>(static_cast<gint>(std::lround(640 * sc)), area.width - 32));
    gtk_widget_set_size_request(palette_entry_, width, -1);
    gtk_scrolled_window_set_min_content_width(reinterpret_cast<GtkScrolledWindow*>(palette_scroll_), width);
    gtk_scrolled_window_set_max_content_width(reinterpret_cast<GtkScrolledWindow*>(palette_scroll_), width);
    // Nine rows are visible, more scroll (row = 36px minimum height plus the 2px gap).
    gtk_scrolled_window_set_max_content_height(reinterpret_cast<GtkScrolledWindow*>(palette_scroll_),
                                               9 * (static_cast<gint>(std::lround(36 * sc)) + 2));
    gtk_widget_set_size_request(palette_list_, width, -1);
    const GtkAllocation at{std::max(0, area.width / 2), static_cast<int>(std::lround(14 * sc)), 1, 1};
    gtk_popover_set_pointing_to(reinterpret_cast<GtkPopover*>(palette_pop_), &at);
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(palette_entry_), "");
    palette_refill();
    if (animations_enabled()) gtk_popover_popup(reinterpret_cast<GtkPopover*>(palette_pop_));
    else gtk_widget_show(palette_pop_);
    gtk_widget_grab_focus(palette_entry_);
}

void BrowserApp::close_palette(bool instant) {
    if (!palette_open()) return;
    if (animations_enabled() && !instant) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(palette_pop_));
    else gtk_widget_hide(palette_pop_);
}

void BrowserApp::palette_refill() {
    if (!palette_list_ || !palette_entry_) return;
    const gchar* raw = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(palette_entry_));
    const palette::Query q = palette::parse_query(raw ? raw : "");
    using palette::Filter;
    const bool all = q.filter == Filter::All;

    std::vector<PaletteRow> cand;
    std::vector<palette::Item> items;
    auto add = [&](PaletteRow r, int floor = 0) {
        items.push_back({r.label, r.detail, floor});
        cand.push_back(std::move(r));
    };

    // 1. Open tabs (source order = tab order).
    if (all || q.filter == Filter::Tabs) {
        for (const auto& t : tabs_) {
            PaletteRow r;
            r.kind = PaletteKind::Tab;
            r.tab = t.get();
            r.label = !t->custom_title.empty() ? t->custom_title : !t->title.empty() ? t->title : t->uri;
            r.detail = t->uri;
            r.icon = "globe";
            add(std::move(r));
        }
    }

    // 2. Actions: the rebindable ones from keybinds.hpp (through run_action, the keybind dispatcher) and menu
    // entries without a shortcut. Most useful first, so an empty query shows those after the tabs.
    if (all || q.filter == Filter::Actions) {
        auto key_of = [&](const std::string& id) {
            const auto list = keymap_.combos(id);
            return list.empty() ? std::string() : keybinds::display(list.front());
        };
        auto bound = [&](const std::string& id) {
            const keybinds::Action* a = keybinds::find_action(id);
            if (!a) return;
            PaletteRow r;
            r.kind = PaletteKind::Action;
            r.label = a->label;
            r.shortcut = key_of(id);
            r.icon = palette_action_icon(id);
            r.action = id;
            add(std::move(r));
        };
        auto extra = [&](const std::string& label, const char* icon, std::function<void()> fn) {
            PaletteRow r;
            r.kind = PaletteKind::Action;
            r.label = label;
            r.icon = icon;
            r.fn = std::move(fn);
            add(std::move(r));
        };
        static const char* kFirst[] = {"new_tab", "new_iso_tab", "reopen_tab", "bookmark", "history", "downloads", "settings",
                                       "find", "focus_url", "tab_switcher", "bookmarks_page", "notes", "reader"};
        for (const char* id : kFirst) bound(id);
        extra("Extensions", "layout-grid", [this]() { open_tab("perow://extensions/", true); });
        if (config_.password_manager_enabled) extra("Passwords", "lock", [this]() { open_tab("perow://passwords/", true); });
        extra("Import data", "download", [this]() { open_tab("perow://import/", true); });
        extra("Set up PEROW", "sliders", [this]() { open_tab("perow://onboarding/", true); });
        extra("Clear browsing data", "trash", [this]() { open_settings("privacy"); });
        for (const auto& a : keybinds::actions()) {
            const std::string id = a.id;
            if (id == "palette") continue;  // this very window
            if (std::find(std::begin(kFirst), std::end(kFirst), id) != std::end(kFirst)) continue;
            bound(id);
        }
        extra("Share page", "share", [this]() { share_current_url(); });
        extra("PEROW AI", "sparkles", [this]() { open_ai_page(); });
        extra("Passkeys", "key", [this]() { open_tab("perow://passkeys/", true); });
        extra("Check for updates", "rotate-cw", [this]() { check_for_updates_now(); });
    }

    // 3. Bookmarks and visited pages: the same sources and ranking the address bar uses (suggest_combined over
    // privacy_.history() and the bookmarks), so the existing privacy rules apply unchanged.
    const bool want_marks = all || q.filter == Filter::Bookmarks;
    const bool want_pages = all || q.filter == Filter::History;
    if (want_marks || want_pages) {
        if (q.text.empty()) {
            // Only reachable with a prefix: show the newest entries.
            std::unordered_set<std::string> seen;
            if (want_marks && !all) {
                const auto& marks = bookmarks_.page_bookmarks();
                for (size_t i = marks.size(); i-- > 0 && cand.size() < palette::kMaxResults;) {
                    if (!is_history_web_url(marks[i].url) || !seen.insert(marks[i].url).second) continue;
                    PaletteRow r;
                    r.kind = PaletteKind::Bookmark;
                    r.label = marks[i].title.empty() ? palette_pretty_url(marks[i].url) : marks[i].title;
                    r.detail = marks[i].url;
                    r.icon = "star";
                    add(std::move(r));
                }
            }
            if (want_pages && !all) {
                const auto& hist = privacy_.history();
                for (size_t i = hist.size(); i-- > 0 && cand.size() < palette::kMaxResults;) {
                    if (!is_history_web_url(hist[i]) || !search_query_from_url(hist[i]).empty() || !seen.insert(hist[i]).second) continue;
                    PaletteRow r;
                    r.kind = PaletteKind::History;
                    r.label = palette_pretty_url(hist[i]);
                    r.detail = hist[i];
                    r.icon = "clock";
                    add(std::move(r));
                }
            }
        } else {
            std::vector<SuggestBookmark> marks;
            for (const auto& b : bookmarks_.page_bookmarks()) marks.push_back(SuggestBookmark{b.url, b.title});
            for (const Suggestion& s : suggest_combined(privacy_.history(), marks, q.text, all ? 16 : 40)) {
                PaletteRow r;
                if (s.kind == SuggestKind::Bookmark && want_marks) {
                    r.kind = PaletteKind::Bookmark;
                    r.label = is_history_web_url(s.label) ? palette_pretty_url(s.label) : s.label;
                    r.icon = "star";
                } else if (s.kind == SuggestKind::Page && want_pages) {
                    r.kind = PaletteKind::History;
                    r.label = palette_pretty_url(s.value);
                    r.icon = "clock";
                } else {
                    continue;  // past searches and recommended searches are not pages
                }
                r.detail = s.value;
                add(std::move(r), 300);  // already ranked by the address-bar rules: keep it listed
            }
        }
    }

    std::vector<PaletteRow> rows;
    for (size_t i : palette::rank(items, q.text)) rows.push_back(cand[i]);
    // 4. The last row always searches the web with what was typed (same path as the address bar).
    if (all && !q.text.empty()) {
        PaletteRow r;
        r.kind = PaletteKind::Web;
        r.label = "Search the web for \"" + q.text + "\"";
        r.detail = q.text;
        r.icon = "search";
        rows.push_back(std::move(r));
    }

    // Rebuild the list widgets.
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(palette_list_));
    for (GList* l = kids; l; l = l->next) gtk_widget_destroy(static_cast<GtkWidget*>(l->data));
    g_list_free(kids);
    palette_rows_ = std::move(rows);
    palette_sel_ = 0;
    gtk_widget_set_visible(palette_hint_, !raw || !*raw);  // the prefix hint only while nothing is typed

    struct Pick { BrowserApp* app; size_t index; };
    for (size_t i = 0; i < palette_rows_.size(); ++i) {
        const PaletteRow& r = palette_rows_[i];
        GtkWidget* b = gtk_button_new();
        gtk_widget_set_can_focus(b, 0);  // a click must not pull the keyboard out of the entry
        gtk_widget_set_focus_on_click(b, 0);
        GtkStyleContext* bctx = gtk_widget_get_style_context(b);
        gtk_style_context_add_class(bctx, "menu-row");
        gtk_style_context_add_class(bctx, "suggest-row");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget* ic = r.kind == PaletteKind::Tab ? palette_favicon(r.tab, window_) : nullptr;
        if (ic) gtk_style_context_add_class(gtk_widget_get_style_context(ic), "icon-sm");
        else {
            ic = gtk_icons::make(r.icon.c_str(), false, 18);
            gtk_style_context_add_class(gtk_widget_get_style_context(ic), "icon-sm");
        }
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), ic, 0, 0, 0);
        GtkWidget* lbl = gtk_label_new(r.label.c_str());
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);  // end
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 10);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 1, 1, 0);
        const char* kind = r.kind == PaletteKind::Tab ? "Tab" : r.kind == PaletteKind::Action ? "Action"
                           : r.kind == PaletteKind::Bookmark ? "Bookmark" : r.kind == PaletteKind::History ? "History" : "Web";
        GtkWidget* kl = gtk_label_new(kind);
        gtk_style_context_add_class(gtk_widget_get_style_context(kl), "menu-key");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(kl), 1.0f);
        gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), kl, 0, 0, 0);
        if (!r.shortcut.empty()) {
            GtkWidget* sl = gtk_label_new(r.shortcut.c_str());
            gtk_style_context_add_class(gtk_widget_get_style_context(sl), "menu-key");
            gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), sl, 0, 0, 8);
        } else if (r.kind == PaletteKind::Tab || r.kind == PaletteKind::Bookmark) {
            // The address, muted, between the title and the kind.
            GtkWidget* ul = gtk_label_new(palette_pretty_url(r.detail).c_str());
            gtk_style_context_add_class(gtk_widget_get_style_context(ul), "menu-key");
            gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(ul), 3);
            gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(ul), 28);
            gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), ul, 0, 0, 8);
        }
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            auto* p = static_cast<Pick*>(d);
            p->app->palette_run(p->index, false);
        }), new Pick{this, i}, +[](gpointer d, void*) { delete static_cast<Pick*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(palette_list_), b, 0, 1, 0);
    }
    if (palette_rows_.empty()) {
        GtkWidget* none = gtk_label_new("No matches");
        gtk_style_context_add_class(gtk_widget_get_style_context(none), "palette-hint");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(none), 0.0f);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(palette_list_), none, 0, 0, 0);
    }
    gtk_widget_show_all(palette_list_);
    palette_select(0);
}

// Highlights row `index` and scrolls it into view.
void BrowserApp::palette_select(int index) {
    if (!palette_list_) return;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(palette_list_));
    int i = 0;
    GtkWidget* sel = nullptr;
    for (GList* l = kids; l; l = l->next, ++i) {
        GtkWidget* w = static_cast<GtkWidget*>(l->data);
        GtkStyleContext* ctx = gtk_widget_get_style_context(w);
        if (i == index && !palette_rows_.empty()) { gtk_style_context_add_class(ctx, "suggest-sel"); sel = w; }
        else gtk_style_context_remove_class(ctx, "suggest-sel");
    }
    g_list_free(kids);
    palette_sel_ = index;
    if (!sel || !palette_scroll_) return;
    GtkAllocation a{};
    gtk_widget_get_allocation(sel, &a);
    GtkAdjustment* adj = gtk_scrolled_window_get_vadjustment(reinterpret_cast<GtkScrolledWindow*>(palette_scroll_));
    if (!adj || a.height <= 1) return;  // not laid out yet: the first row is on top anyway
    const double top = gtk_adjustment_get_value(adj), page = gtk_adjustment_get_page_size(adj);
    if (a.y < top) gtk_adjustment_set_value(adj, a.y);
    else if (a.y + a.height > top + page) gtk_adjustment_set_value(adj, a.y + a.height - page);
}

// Runs a row: the popover closes first, then the action starts on the next idle turn so focus is settled.
void BrowserApp::palette_run(size_t index, bool new_tab) {
    if (index >= palette_rows_.size()) return;
    const PaletteRow r = palette_rows_[index];  // copy: the list is rebuilt when the popover is reused
    close_palette(true);
    defer_ui([this, r, new_tab]() {
        switch (r.kind) {
            case PaletteKind::Tab:
                if (tab_alive(r.tab)) select_tab(r.tab);
                break;
            case PaletteKind::Action:
                if (!r.action.empty()) run_action(r.action);
                else if (r.fn) r.fn();
                break;
            case PaletteKind::Bookmark:
            case PaletteKind::History:
                if (new_tab) open_tab(r.detail, true);
                else navigate_typed(r.detail);
                break;
            case PaletteKind::Web:
                if (new_tab) open_tab(normalize_user_input(r.detail, config_), true);
                else navigate_typed(r.detail);
                break;
        }
    });
}

// Keys of the open palette. true = handled here. Everything else (typing, Ctrl+A, ...) reaches the entry.
bool BrowserApp::palette_key(guint keyval, guint state) {
    const bool ctrl = (state & GDK_CONTROL_MASK) != 0, alt = (state & GDK_MOD1_MASK) != 0;
    const bool shift = (state & GDK_SHIFT_MASK) != 0, super = (state & GDK_SUPER_MASK) != 0;
    const int n = static_cast<int>(palette_rows_.size());
    auto step = [&](int delta) {
        if (n == 0) return;
        palette_select(((palette_sel_ + delta) % n + n) % n);  // wraps at both ends
    };
    if (keyval == GDK_KEY_Escape) { close_palette(); return true; }
    if (keyval == GDK_KEY_Down) { step(1); return true; }
    if (keyval == GDK_KEY_Up) { step(-1); return true; }
    if (keyval == GDK_KEY_Tab && !ctrl) { step(1); return true; }
    if (keyval == GDK_KEY_ISO_Left_Tab) { step(-1); return true; }
    if (keyval == GDK_KEY_Page_Down) { if (n) palette_select(std::min(n - 1, palette_sel_ + 9)); return true; }
    if (keyval == GDK_KEY_Page_Up) { if (n) palette_select(std::max(0, palette_sel_ - 9)); return true; }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        if (n > 0) palette_run(static_cast<size_t>(palette_sel_), ctrl);
        return true;
    }
    // The shortcut that opens the palette closes it again.
    const gchar* raw_name = gdk_keyval_name(keyval);
    const std::string key_name = keybinds::key_from_display(raw_name ? raw_name : "");
    if (!keybinds::is_modifier_key(key_name) && keymap_.match(ctrl, alt, shift, super, key_name) == "palette") {
        close_palette();
        return true;
    }
    return false;
}

// ==================== TAB SEARCH (Ctrl+Shift+E) ====================
// [tabs] A54: a popover with one entry and the open tabs of this window, ranked by fuzzy_score (ui_tabs.hpp). Windows
// are separate processes, so only this window's tabs are listed. Private and Tor tabs are listed too: nothing here
// is stored or sent anywhere. Same widgets and style classes as the quick find popover; Enter switches to the tab.
bool BrowserApp::tab_search_open() const { return tab_search_pop_ && gtk_widget_is_visible(tab_search_pop_); }

void BrowserApp::toggle_tab_search() {
    if (tab_search_open()) { close_tab_search(); return; }
    if (!content_row_ || !window_) return;
    if (palette_open()) close_palette(true);
    const double sc = std::clamp(config_.ui_scale, 0.75, 2.0);
    if (!tab_search_pop_) {
        tab_search_pop_ = gtk_popover_new(content_row_);
        auto* pop = reinterpret_cast<GtkPopover*>(tab_search_pop_);
        GtkStyleContext* pctx = gtk_widget_get_style_context(tab_search_pop_);
        gtk_style_context_add_class(pctx, "menu-popover");
        gtk_style_context_add_class(pctx, "palette-popover");
        gtk_popover_set_position(pop, GTK_POS_BOTTOM);  // modal on purpose: a click outside closes it
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
        gtk_container_add(reinterpret_cast<GtkContainer*>(tab_search_pop_), box);
        tab_search_entry_ = gtk_entry_new();
        gtk_style_context_add_class(gtk_widget_get_style_context(tab_search_entry_), "palette-entry");
        gtk_entry_set_placeholder_text(reinterpret_cast<GtkEntry*>(tab_search_entry_), "Search open tabs");
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), tab_search_entry_, 0, 0, 0);
        tab_search_scroll_ = gtk_scrolled_window_new(nullptr, nullptr);
        gtk_scrolled_window_set_policy(reinterpret_cast<GtkScrolledWindow*>(tab_search_scroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
        gtk_scrolled_window_set_propagate_natural_height(reinterpret_cast<GtkScrolledWindow*>(tab_search_scroll_), 1);
        tab_search_list_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_container_add(reinterpret_cast<GtkContainer*>(tab_search_scroll_), tab_search_list_);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(box), tab_search_scroll_, 1, 1, 0);
        horeyeus_signal_connect(tab_search_entry_, "changed", reinterpret_cast<GCallback>(+[](GtkEditable*, gpointer d) {
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            static_cast<BrowserApp*>(d)->tab_search_refill();
        }), this);
        horeyeus_signal_connect(tab_search_entry_, "key-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
            if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
            guint keyval = 0, state = 0;
            gdk_event_get_keyval(ev, &keyval);
            gdk_event_get_state(ev, &state);
            return static_cast<BrowserApp*>(d)->tab_search_key(keyval, state) ? 1 : 0;
        }), this);
        gtk_widget_show_all(box);
    }
    GtkAllocation area{};
    gtk_widget_get_allocation(content_row_, &area);
    const gint width = std::max<gint>(240, std::min<gint>(static_cast<gint>(std::lround(520 * sc)), area.width - 32));
    gtk_widget_set_size_request(tab_search_entry_, width, -1);
    gtk_scrolled_window_set_min_content_width(reinterpret_cast<GtkScrolledWindow*>(tab_search_scroll_), width);
    gtk_scrolled_window_set_max_content_width(reinterpret_cast<GtkScrolledWindow*>(tab_search_scroll_), width);
    gtk_scrolled_window_set_max_content_height(reinterpret_cast<GtkScrolledWindow*>(tab_search_scroll_),
                                               9 * (static_cast<gint>(std::lround(36 * sc)) + 2));
    gtk_widget_set_size_request(tab_search_list_, width, -1);
    const GtkAllocation at{std::max(0, area.width / 2), static_cast<int>(std::lround(14 * sc)), 1, 1};
    gtk_popover_set_pointing_to(reinterpret_cast<GtkPopover*>(tab_search_pop_), &at);
    gtk_entry_set_text(reinterpret_cast<GtkEntry*>(tab_search_entry_), "");
    tab_search_refill();
    if (animations_enabled()) gtk_popover_popup(reinterpret_cast<GtkPopover*>(tab_search_pop_));
    else gtk_widget_show(tab_search_pop_);
    gtk_widget_grab_focus(tab_search_entry_);
}

void BrowserApp::close_tab_search(bool instant) {
    if (!tab_search_open()) return;
    if (animations_enabled() && !instant) gtk_popover_popdown(reinterpret_cast<GtkPopover*>(tab_search_pop_));
    else gtk_widget_hide(tab_search_pop_);
}

void BrowserApp::tab_search_refill() {
    if (!tab_search_list_ || !tab_search_entry_) return;
    const gchar* raw = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(tab_search_entry_));
    const std::string query = raw ? raw : "";
    std::vector<uitabs::TabEntry> entries;
    for (const auto& t : tabs_) entries.push_back({!t->custom_title.empty() ? t->custom_title : !t->title.empty() ? t->title : t->uri, t->uri});
    const std::vector<size_t> order = uitabs::rank_tabs(query, entries);

    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(tab_search_list_));
    for (GList* l = kids; l; l = l->next) gtk_widget_destroy(static_cast<GtkWidget*>(l->data));
    g_list_free(kids);
    tab_search_rows_.clear();
    tab_search_sel_ = 0;
    struct Pick { BrowserApp* app; size_t index; };
    for (size_t pos = 0; pos < order.size(); ++pos) {
        BrowserTab* t = tabs_[order[pos]].get();
        if (query.empty() && t == current_tab_) tab_search_sel_ = static_cast<int>(pos);  // starts on the tab you are on
        tab_search_rows_.push_back(t);
        GtkWidget* b = gtk_button_new();
        gtk_widget_set_can_focus(b, 0);  // a click must not pull the keyboard out of the entry
        gtk_widget_set_focus_on_click(b, 0);
        GtkStyleContext* bctx = gtk_widget_get_style_context(b);
        gtk_style_context_add_class(bctx, "menu-row");
        gtk_style_context_add_class(bctx, "suggest-row");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget* ic = palette_favicon(t, window_);
        if (ic) gtk_style_context_add_class(gtk_widget_get_style_context(ic), "icon-sm");
        else {
            ic = gtk_icons::make("globe", false, 18);
            gtk_style_context_add_class(gtk_widget_get_style_context(ic), "icon-sm");
        }
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), ic, 0, 0, 0);
        const std::string& title = entries[order[pos]].title;
        GtkWidget* lbl = gtk_label_new(uitabs::plain_line(title, 120).c_str());  // gtk_label_new: plain text, no markup
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(lbl), 0.0f);
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(lbl), 3);  // end
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(lbl), 10);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(row), lbl, 1, 1, 0);
        GtkWidget* ul = gtk_label_new(uitabs::plain_line(palette_pretty_url(t->uri), 120).c_str());
        gtk_style_context_add_class(gtk_widget_get_style_context(ul), "menu-key");
        gtk_label_set_ellipsize(reinterpret_cast<GtkLabel*>(ul), 3);
        gtk_label_set_max_width_chars(reinterpret_cast<GtkLabel*>(ul), 28);
        gtk_box_pack_end(reinterpret_cast<GtkBox*>(row), ul, 0, 0, 8);
        gtk_container_add(reinterpret_cast<GtkContainer*>(b), row);
        g_signal_connect_data(b, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer d) {
            if (!app_alive_flag() || !app_alive_flag()->load()) return;
            auto* p = static_cast<Pick*>(d);
            p->app->tab_search_run(p->index);
        }), new Pick{this, pos}, +[](gpointer d, void*) { delete static_cast<Pick*>(d); }, 0);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_search_list_), b, 0, 1, 0);
    }
    if (tab_search_rows_.empty()) {
        GtkWidget* none = gtk_label_new("No matching tabs");
        gtk_style_context_add_class(gtk_widget_get_style_context(none), "palette-hint");
        gtk_label_set_xalign(reinterpret_cast<GtkLabel*>(none), 0.0f);
        gtk_box_pack_start(reinterpret_cast<GtkBox*>(tab_search_list_), none, 0, 0, 0);
    }
    gtk_widget_show_all(tab_search_list_);
    tab_search_select(tab_search_sel_);
}

// Highlights row `index` and scrolls it into view.
void BrowserApp::tab_search_select(int index) {
    if (!tab_search_list_) return;
    GList* kids = gtk_container_get_children(reinterpret_cast<GtkContainer*>(tab_search_list_));
    int i = 0;
    GtkWidget* sel = nullptr;
    for (GList* l = kids; l; l = l->next, ++i) {
        GtkWidget* w = static_cast<GtkWidget*>(l->data);
        GtkStyleContext* ctx = gtk_widget_get_style_context(w);
        if (i == index && !tab_search_rows_.empty()) { gtk_style_context_add_class(ctx, "suggest-sel"); sel = w; }
        else gtk_style_context_remove_class(ctx, "suggest-sel");
    }
    g_list_free(kids);
    tab_search_sel_ = index;
    if (!sel || !tab_search_scroll_) return;
    GtkAllocation a{};
    gtk_widget_get_allocation(sel, &a);
    GtkAdjustment* adj = gtk_scrolled_window_get_vadjustment(reinterpret_cast<GtkScrolledWindow*>(tab_search_scroll_));
    if (!adj || a.height <= 1) return;
    const double top = gtk_adjustment_get_value(adj), page = gtk_adjustment_get_page_size(adj);
    if (a.y < top) gtk_adjustment_set_value(adj, a.y);
    else if (a.y + a.height > top + page) gtk_adjustment_set_value(adj, a.y + a.height - page);
}

// Switches to the chosen tab: the popover closes first, the switch happens on the next idle turn so focus is settled.
void BrowserApp::tab_search_run(size_t index) {
    if (index >= tab_search_rows_.size()) return;
    BrowserTab* t = tab_search_rows_[index];
    close_tab_search(true);
    defer_ui([this, t]() { if (tab_alive(t)) select_tab(t); });
}

// Keys of the open tab search. true = handled here; everything else (typing, Ctrl+A, ...) reaches the entry.
bool BrowserApp::tab_search_key(guint keyval, guint state) {
    const bool ctrl = (state & GDK_CONTROL_MASK) != 0, alt = (state & GDK_MOD1_MASK) != 0;
    const bool shift = (state & GDK_SHIFT_MASK) != 0, super = (state & GDK_SUPER_MASK) != 0;
    const int n = static_cast<int>(tab_search_rows_.size());
    auto step = [&](int delta) {
        if (n == 0) return;
        tab_search_select(((tab_search_sel_ + delta) % n + n) % n);  // wraps at both ends
    };
    if (keyval == GDK_KEY_Escape) { close_tab_search(); return true; }
    if (keyval == GDK_KEY_Down) { step(1); return true; }
    if (keyval == GDK_KEY_Up) { step(-1); return true; }
    if (keyval == GDK_KEY_Tab && !ctrl) { step(1); return true; }
    if (keyval == GDK_KEY_ISO_Left_Tab) { step(-1); return true; }
    if (keyval == GDK_KEY_Page_Down) { if (n) tab_search_select(std::min(n - 1, tab_search_sel_ + 9)); return true; }
    if (keyval == GDK_KEY_Page_Up) { if (n) tab_search_select(std::max(0, tab_search_sel_ - 9)); return true; }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        if (n > 0) tab_search_run(static_cast<size_t>(tab_search_sel_));
        return true;
    }
    // The shortcut that opens the tab search closes it again.
    const gchar* raw_name = gdk_keyval_name(keyval);
    const std::string key_name = keybinds::key_from_display(raw_name ? raw_name : "");
    if (!keybinds::is_modifier_key(key_name) && keymap_.match(ctrl, alt, shift, super, key_name) == "tab_search") {
        close_tab_search();
        return true;
    }
    return false;
}

void BrowserApp::on_cmd_activate(GtkEntry* entry, gpointer data) {
    const gchar* txt = gtk_entry_get_text(entry);
    static_cast<BrowserApp*>(data)->execute_command(txt ? txt : "");
}

gboolean BrowserApp::on_cmd_key_press(GtkWidget*, GdkEvent* event, gpointer data) {
    guint keyval = 0;
    gdk_event_get_keyval(event, &keyval);
    if (keyval == GDK_KEY_Escape) { static_cast<BrowserApp*>(data)->close_command_prompt(); return 1; }
    return 0;
}

void BrowserApp::on_find_changed(GtkEntry* entry, gpointer data) {
    if (g_find.seeding) return;  // filled from the selection: open_find_bar searches
    g_find.from_selection = false;
    const gchar* t = gtk_entry_get_text(entry);
    static_cast<BrowserApp*>(data)->find_in_page(t ? t : "", true, false);
}

gboolean BrowserApp::on_find_key_press(GtkWidget*, GdkEvent* event, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    guint keyval = 0, state = 0;
    gdk_event_get_keyval(event, &keyval);
    gdk_event_get_state(event, &state);
    if (keyval == GDK_KEY_Escape) { app->close_find_bar(); return 1; }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
        const gchar* t = gtk_entry_get_text(reinterpret_cast<GtkEntry*>(app->find_entry_));
        if (app->current_tab_ && app->current_tab_->web_view && t && *t) {
            WebKitFindController* fc = webkit_web_view_get_find_controller(app->current_tab_->web_view);
            if (fc) {  // Enter: next match; Shift+Enter: previous match
                (void)fc;
                if (state & GDK_SHIFT_MASK) app->find_in_page(t, false, true);
                else app->find_in_page(t, true, false);
            }
        }
        return 1;
    }
    return 0;
}

// [fix] item 1: mouse gestures, recognised by the host. WebKitGTK fires the page's contextmenu on right-button PRESS and the
// GTK menu then grabs the pointer, so the page never sees mousemove or mouseup. So (setting on, web page, not goudp) the press is
// held back (a copy is kept), the drag is followed here, and on release either the gesture runs or the press is replayed so the
// normal context menu opens. The menu is never lost: every failure path replays, and a 5 s timeout replays too.
namespace {
struct GestureState {
    BrowserApp* app = nullptr;
    BrowserTab* tab = nullptr;
    WebKitWebView* view = nullptr;
    ui_fix::GestureTracker tracker;
    GdkEvent* saved = nullptr;  // copy of the held right-button press
    bool bypass = false;        // one-shot: the replay of the saved press goes through our own handler
    std::function<bool()> view_ok;  // app alive, tab still there and still showing this view (set where BrowserApp is private-accessible)
    guint timer = 0;
    ~GestureState() {
        if (timer) g_source_remove(timer);
        if (saved) gdk_event_free(saved);
    }
};
void gesture_stop_timer(GestureState* g) { if (g->timer) { g_source_remove(g->timer); g->timer = 0; } }
// Forget the held press without replaying it (the tab or the app is going away, or the grab was taken from us).
void gesture_drop(GestureState* g) {
    gesture_stop_timer(g);
    if (g->saved) { gdk_event_free(g->saved); g->saved = nullptr; }
    g->tracker.reset();
}
// Let the held press through to the page, so its normal context menu opens.
void gesture_replay(GestureState* g) {
    gesture_stop_timer(g);
    GdkEvent* ev = g->saved;
    g->saved = nullptr;
    g->tracker.reset();
    if (!ev) return;
    if (g->view_ok && g->view_ok()) {
        g->bypass = true;
        gtk_widget_event(reinterpret_cast<GtkWidget*>(g->view), ev);
        g->bypass = false;
    }
    gdk_event_free(ev);
}
bool gesture_view_ok(GestureState* g) { return g->view_ok && g->view_ok(); }
}  // namespace

void BrowserApp::attach_mouse_gestures(BrowserTab* tab) {
    if (!tab || !tab->web_view || g_object_get_data(tab->web_view, "pw-gesture")) return;
    auto* g = new GestureState;
    g->app = this;
    g->tab = tab;
    g->view = tab->web_view;
    g->view_ok = [this, tab, view = tab->web_view]() {
        return app_alive_flag() && app_alive_flag()->load() && tab_alive(tab) && tab->web_view == view;
    };
    g_object_set_data_full(tab->web_view, "pw-gesture", g, +[](gpointer p) { delete static_cast<GestureState*>(p); });
    GtkWidget* w = reinterpret_cast<GtkWidget*>(tab->web_view);
    gtk_widget_add_events(w, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON3_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
    // The handlers hold a plain pointer: the state lives as long as the view (freed with it), and every handler checks the tab.
    horeyeus_signal_connect(w, "button-press-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        auto* g = static_cast<GestureState*>(d);
        if (g->bypass || !app_alive_flag() || !app_alive_flag()->load()) return 0;
        guint button = 0;
        if (!gdk_event_get_button(ev, &button) || button != 3 || gdk_event_get_event_type(ev) != 4 /* GDK_BUTTON_PRESS */) return 0;
        if (g->saved) gesture_drop(g);  // a press while one is held: the old release was lost; start over with this one
        if (!g->app->config_.mouse_gestures || !gesture_view_ok(g)) return 0;
        const gchar* uri = webkit_web_view_get_uri(g->view);
        if (!ui_fix::gesture_press_wanted(true, uri && is_web_uri(uri), static_cast<bool>(g->tab->udp))) return 0;
        double x = 0, y = 0;
        if (!gdk_event_get_coords(ev, &x, &y)) return 0;
        GdkEvent* copy = gdk_event_copy(ev);
        if (!copy) return 0;
        g->saved = copy;
        g->tracker.begin(x, y);
        g->timer = g_timeout_add(5000, +[](gpointer p) -> gboolean {
            auto* gs = static_cast<GestureState*>(p);
            gs->timer = 0;
            gesture_replay(gs);  // safety: the release never came
            return 0;
        }, g);
        return 1;
    }), g);
    horeyeus_signal_connect(w, "motion-notify-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        auto* g = static_cast<GestureState*>(d);
        if (!g->saved) return 0;
        guint state = 0;
        gdk_event_get_state(ev, &state);
        if (!(state & GDK_BUTTON3_MASK) || !gesture_view_ok(g)) { gesture_replay(g); return 0; }  // the release got lost
        double x = 0, y = 0;
        if (gdk_event_get_coords(ev, &x, &y)) g->tracker.move(x, y);
        return 1;
    }), g);
    horeyeus_signal_connect(w, "button-release-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        auto* g = static_cast<GestureState*>(d);
        if (!g->saved) return 0;
        guint button = 0;
        if (!gdk_event_get_button(ev, &button) || button != 3) return 0;
        if (!gesture_view_ok(g)) { gesture_drop(g); return 0; }
        double x = 0, y = 0;
        if (gdk_event_get_coords(ev, &x, &y)) g->tracker.move(x, y);
        const std::string name = g->tracker.result();
        if (name.empty()) { gesture_replay(g); return 1; }  // no gesture: the normal context menu
        gesture_drop(g);
        g->app->run_mouse_gesture(g->tab, name);
        return 1;
    }), g);
    horeyeus_signal_connect(w, "leave-notify-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent* ev, gpointer d) -> gboolean {
        auto* g = static_cast<GestureState*>(d);
        if (!g->saved) return 0;
        guint state = 0;
        gdk_event_get_state(ev, &state);
        if (!(state & GDK_BUTTON3_MASK)) gesture_replay(g);  // left with the button already up: the release was missed
        return 0;
    }), g);
    horeyeus_signal_connect(w, "grab-broken-event", reinterpret_cast<GCallback>(+[](GtkWidget*, GdkEvent*, gpointer d) -> gboolean {
        gesture_drop(static_cast<GestureState*>(d));  // another window took the pointer: no menu should pop up later
        return 0;
    }), g);
}

// [fix] item 1: a recognised gesture ("back", "forward", "reload", "close"): the former gesture: page-message code, unchanged
// in effect. Only the tab shown, only with the setting on, at most one per 300 ms; back/forward only when possible; close never
// for a pinned or the last tab.
void BrowserApp::run_mouse_gesture(BrowserTab* sender, const std::string& name) {
    if (!sender || !sender->web_view || !config_.mouse_gestures || !tab_alive(sender) || sender != current_tab_ || sender->udp) return;
    if (name != "back" && name != "forward" && name != "reload" && name != "close") return;
    TabExtra& ex = tab_extra(sender->web_view);
    const int64_t now_ms = g_get_monotonic_time() / 1000;
    if (!ui_fix::gesture_rate_ok(now_ms, ex.last_gesture_ms)) return;
    ex.last_gesture_ms = now_ms;
    if (name == "back") { if (webkit_web_view_can_go_back(sender->web_view)) { go_step_view_ = sender->web_view; webkit_web_view_go_back(sender->web_view); } }
    else if (name == "forward") { if (webkit_web_view_can_go_forward(sender->web_view)) { go_step_view_ = sender->web_view; webkit_web_view_go_forward(sender->web_view); } }
    else if (name == "reload") { go_step_view_ = sender->web_view; webkit_web_view_reload(sender->web_view); }
    else if (!sender->pinned && tabs_.size() > 1) {  // close: deferred (we are inside the view's own event); never the last or a pinned tab
        struct Close { BrowserApp* app; BrowserTab* tab; std::shared_ptr<std::atomic<bool>> alive; };
        g_idle_add(+[](gpointer p) -> gboolean {
            std::unique_ptr<Close> c(static_cast<Close*>(p));
            if (c->alive && c->alive->load() && c->app->tab_alive(c->tab) && !c->tab->pinned && c->app->tabs_.size() > 1) c->app->close_tab(c->tab);
            return 0;
        }, new Close{this, sender, app_alive_flag()});
    }
}

// ==================== PAGE MESSAGE BRIDGE ====================
void BrowserApp::on_script_message(WebKitUserContentManager* manager, WebKitJavascriptResult* res, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (!res) return;
    JSCValue* val = webkit_javascript_result_get_js_value(res);
    if (!val || !jsc_value_is_string(val)) return;
    gchar* s = jsc_value_to_string(val);
    std::string msg = s ? s : "";
    if (s) g_free(s);

    if (msg.size() > 24 * 1024 * 1024) return;
    BrowserTab* sender = nullptr;
    for (auto& tab : app->tabs_) if(tab->content_manager == manager) {sender=tab.get();break;}
    if (!sender && app->ai_panel_tab_ && app->ai_panel_tab_->content_manager == manager) {
        // The AI panel speaks only the AI bridge: nothing else it posts is looked at.
        const std::string ai_prefix = "@internal:" + app->config_.bridge_token + ":ai_";
        if (msg.rfind(ai_prefix, 0) != 0) return;
        sender = app->ai_panel_tab_.get();
    }
    if (!sender || !sender->web_view || sender->udp) return;
    const char* source = webkit_web_view_get_uri(sender->web_view);
    handle_page_message(app, sender, source ? source : "", std::move(msg));
}

// ==================== PAGE MESSAGE HANDLER ====================
// Shared by the WebKit message bridge and the token-checked perow://act/ route (route_page_action).
void BrowserApp::handle_page_message(BrowserApp* app, BrowserTab* sender, std::string source_uri, std::string msg) {
    if (!app || !sender || !sender->web_view) return;
    // ==================== TRUST AND ORIGIN CHECK ====================
    const std::string prefix = "@internal:" + app->config_.bridge_token + ":";
    const std::string src_origin = origin_of_url(source_uri);
    const std::string allowed_proj_origin = origin_of_url(
        app->account_.api_origin.empty() ? "https://horeyeus.com" : app->account_.api_origin);
    bool trusted = msg.rfind(prefix,0)==0 && source_uri.rfind("perow://",0)==0;
    if (trusted) msg.erase(0,prefix.size());
    else if (msg == "open_cmd") { if(app->config_.vim_mode_enabled) app->open_command_prompt(); return; }
    else if (msg == "media_fs:enter") {
        if (app->config_.auto_fullscreen_videos && sender == app->current_tab_ && !app->split_tab_ && source_uri.rfind("perow://", 0) != 0) {
            app->enter_media_fullscreen(sender->web_view, true);
        }
        return;
    } else if (msg == "media_fs:exit") {
        if (sender == app->current_tab_ && app->is_auto_media_fullscreen_) app->leave_media_fullscreen(false);
        return;
    }
    else if (msg.rfind("resources:",0)==0) { if(msg.size()>4106)return; }
    else if (msg.rfind("scroll-pos:", 0) == 0) {
        // Plain web content (the page's own script): never trusted, only ever a number that is remembered in memory.
        if (msg.size() > 64 || !is_web_uri(source_uri) || sender->udp) return;
        const std::string body = msg.substr(11);
        const size_t k = body.find("\"y\"");
        if (k == std::string::npos) return;
        size_t q = body.find(':', k + 3);
        if (q == std::string::npos) return;
        ++q;
        while (q < body.size() && (body[q] == ' ' || body[q] == '\t')) ++q;
        long long y = 0;
        size_t digits = 0;
        for (; q < body.size() && body[q] >= '0' && body[q] <= '9' && digits < 12; ++q, ++digits) y = y * 10 + (body[q] - '0');
        if (digits == 0) return;
        y = std::clamp<long long>(y, 0, 10000000);
        TabExtra& ex = tab_extra(sender->web_view);
        if (ex.scroll.size() >= 200 && !ex.scroll.count(source_uri)) ex.scroll.erase(ex.scroll.begin());
        ex.scroll[source_uri] = static_cast<int>(y);
        return;
    }
    else if (msg.rfind("hide-element:", 0) == 0) {
        // Posted by the element picker the user started from the menu (a few minutes at most), for the page of the sending tab:
        // the host must be that page's own host and the selector must pass the same checks as when it is applied.
        if (msg.size() > 400 || sender->udp || sender->isolated || sender->tor_enabled || app->config_.tor_whole_browser || !is_web_uri(source_uri)) return;
        TabExtra& ex = tab_extra(sender->web_view);
        const int64_t now_ms = g_get_monotonic_time() / 1000;
        if (ex.picker_until_ms == 0 || now_ms > ex.picker_until_ms) return;
        std::map<std::string, std::string> f;
        if (!json_string_members(msg.substr(13), f) || !f.count("host") || !f.count("selector")) return;
        const std::string site = SitePrefs::host_of(source_uri);
        const std::string& sel = f["selector"];
        if (site.empty() || f["host"] != site || sel.empty() || sel.size() > 300 || !hide_selector_is_safe(sel)) return;
        for (unsigned char ch : sel) if (ch < 0x20 || ch == 0x7F || ch == '{' || ch == '}' || ch == '<') return;
        if (sel.find("*/") != std::string::npos) return;
        ex.picker_until_ms = 0;  // one click per start
        if (g_site_prefs.add_hidden_selector(site, sel)) {
            site_prefs_save();
            app->show_status_toast("Hidden on " + site + ". Undo in Site settings.", 5000);
        } else {
            app->show_status_toast("Could not remember this element (limit reached or already hidden).", 5000);
        }
        return;
    }
    else if (msg.rfind("password-generate:", 0) == 0) {
        // The "Use a strong password" button of a sign-up form on an ordinary web page: untrusted. Only the tab shown, only
        // with the password manager on, at most one answer per 300 ms; the payload is ignored (20 characters, with symbols).
        if (msg.size() > 200 || sender != app->current_tab_ || sender->udp || !app->config_.password_manager_enabled || !is_web_uri(source_uri)) return;
        TabExtra& ex = tab_extra(sender->web_view);
        const int64_t now_ms = g_get_monotonic_time() / 1000;
        if (now_ms - ex.last_pw_ms < 300) return;
        ex.last_pw_ms = now_ms;
        std::string pw = generate_password(20, true);
        if (pw.size() != 20) return;  // the random source failed: never offer a weak password
        const std::string js = "window.__horeyeusPasswordReceiver&&window.__horeyeusPasswordReceiver(" + content_scripts_detail::js_literal(pw) + ")";
        webkit_web_view_evaluate_javascript(sender->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        std::fill(pw.begin(), pw.end(), '\0');
        return;
    }
    else if (msg.rfind("ext_install:",0)==0) {
        if(msg.size()>1024*1024 || !parse_web_address(source_uri).valid || source_uri.rfind("https://",0)!=0)return;
    } else if (msg.rfind("theme_install:",0)==0) {
        if(msg.size()>65536 || !parse_web_address(source_uri).valid || source_uri.rfind("https://",0)!=0)return;
    } else if (msg.rfind("account_sync:", 0) == 0 || msg == "account_signout:") {
        if (src_origin.empty() || src_origin != allowed_proj_origin || msg.size() > 8192) return;
    } else return;
    // ==================== TOR-BLOCKED PAGE ACTIONS ====================
    if (trusted && (msg == "tor_retry" || msg == "tor_direct")) {
        std::string target=sender->pending_tor_url;
        if(target.empty())return;
        if(msg=="tor_retry") {
            auto st=app->tor_.ensure_tor_ready(app->config_.tor_socks_port);
            if(!st.running){app->show_status_toast(st.message);return;}
            app->active_tor_proxy_uri_=st.proxy_uri;
        } else if(app->config_.tor_whole_browser) app->toggle_tor_whole_browser();
        sender->pending_tor_url.clear(); sender->uri=target;
        app->rebuild_tab_webview(sender,true,msg=="tor_retry");
        return;
    }

    // ==================== DISPATCH: PAGE COMMANDS, DOWNLOADS, SITE DATA, HISTORY ====================
    if (msg == "open_cmd") {
        if (app->config_.vim_mode_enabled) app->open_command_prompt();
    } else if (msg == "devtools" || msg == "cfg_devtools") {
        app->execute_command("devtools");
    } else if (msg == "share_url") {
        // From a page of PEROW (Settings) the page meant is the website shown last, not that page itself.
        if (source_uri.rfind("perow://", 0) != 0) { app->share_current_url(); return; }
        BrowserTab* web = app->last_web_tab_;
        if (web && app->tab_alive(web) && web->web_view && is_web_uri(web->uri)) app->share_current_url(web);
        else app->show_status_toast("Open a website first, then share it.");
    } else if (trusted && !page_messages::data_command(msg).empty()) {  // "Delete browsing data" buttons
        app->execute_command(page_messages::data_command(msg));
    } else if (msg == "check_updates") {
        app->check_for_updates_now();
    } else if (msg == "new_tab:") {
        app->open_tab(app->config_.new_tab_url(), true);
    } else if (msg == "dup_tab:") {
        app->duplicate_current_tab();
    } else if (msg == "mute_tab:") {
        app->toggle_mute_current_tab();
    } else if (msg == "reader_toggle:") {
        app->toggle_reader_mode();
    } else if (msg == "print_page:") {
        app->print_current_page();
    } else if (msg == "find_open:") {
        app->open_find_bar();
    } else if (trusted && msg.rfind("reopen-closed:", 0) == 0) {
        const int idx = extract_json_int_field(msg.substr(14), "index", -1);
        if (idx >= 0 && static_cast<size_t>(idx) < g_closed_tabs.items().size()) {
            const ClosedTab ct = g_closed_tabs.items()[static_cast<size_t>(idx)];
            g_closed_tabs.remove_at(static_cast<size_t>(idx));
            closed_tabs_save();
            BrowserTab* t = app->open_tab(ct.url, true);
            if (t && ct.pinned) app->set_tab_pinned(t, true, false);
        }
    } else if (msg == "dl_clear_done:") {
        port::drop_finished_downloads(app->downloads_);
        app->update_downloads_button();
        if (g_downloads_push) g_downloads_push(true);
    } else if (msg.rfind("dl_cancel:", 0) == 0) {
        const std::string id = msg.substr(10);
        for (auto& d : app->downloads_) {
            if (std::to_string(d.id) != id || d.status != "downloading") continue;
            d.status = "canceled";  // the "failed" signal keeps this
            WebKitDownload* handle = nullptr;
            for (const auto& a : app->active_downloads_) if (a.id == d.id) handle = a.handle;
            if (handle) webkit_download_cancel(handle);  // may change active_downloads_: nothing of it is used after this
            break;
        }
        app->update_downloads_button();
        if (g_downloads_push) g_downloads_push(true);
    } else if (trusted && (msg.rfind("download-open:", 0) == 0 || msg.rfind("download-show:", 0) == 0 ||
                           msg.rfind("download-copy-link:", 0) == 0)) {
        // Row actions: the id must be one of our own list entries; the page never supplies a path.
        const bool open_it = msg.rfind("download-open:", 0) == 0, show_it = msg.rfind("download-show:", 0) == 0;
        const std::string id = msg.substr(msg.find(':') + 1);
        const DownloadItemInfo* hit = nullptr;
        for (const auto& d : app->downloads_) if (std::to_string(d.id) == id) { hit = &d; break; }
        if (!hit) return;
        if (!open_it && !show_it) {
            if (!hit->url.empty()) { app->copy_text_to_clipboard(hit->url); app->show_status_toast("LINK COPIED", 2500); }
        } else if (hit->status != "completed" || hit->dest_path.empty()) {
            app->show_status_toast("That download is not finished.", 3500);
        } else {
            std::error_code fec;
            const fs::path dest(hit->dest_path);
            if (!fs::exists(dest, fec)) {
                app->show_status_toast("The file is gone: " + dest.filename().string(), 5000);
            } else if (show_it) {
                open_path_detached(dest.parent_path().string());  // the folder that holds it
            } else {
                std::string ext = dest.extension().string();
                for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                static const char* kRisky[] = {".desktop", ".sh", ".run", ".bin", ".appimage", ".jar", ".exe", ".bat", ".cmd", ".com", ".scr", ".ps1", ".command"};
                bool risky = false;
                for (const char* r : kRisky) if (ext == r) risky = true;
                if (risky) app->show_status_toast("Programs are not opened from here; use Show in folder.", 6000);
                else open_path_detached(dest.string());
            }
        }
    } else if (trusted && msg.rfind("download-retry:", 0) == 0) {
        // Starts a failed download again from its stored address. The id must be one of our own failed entries.
        const std::string id = msg.substr(15);
        size_t at = app->downloads_.size();
        for (size_t i = 0; i < app->downloads_.size(); ++i) if (std::to_string(app->downloads_[i].id) == id) { at = i; break; }
        if (at >= app->downloads_.size()) return;
        const DownloadItemInfo old = app->downloads_[at];
        if (old.status.rfind("failed", 0) != 0 || !is_web_uri(old.url) || old.url.size() > 8192) return;
        if (g_download_private.count(old.id)) {
            app->show_status_toast("This download came from a private tab: open the link there again.", 5000);
            return;
        }
        app->downloads_.erase(app->downloads_.begin() + static_cast<std::ptrdiff_t>(at));  // the new attempt takes its place
        g_download_private.erase(old.id);
        app->update_downloads_button();
        if (g_downloads_push) g_downloads_push(true);
        webkit_web_context_download_uri(app->web_ctx_, old.url.c_str());
    } else if (trusted && (msg.rfind("site-pref-set:", 0) == 0 || msg.rfind("site-pref-clear:", 0) == 0) &&
               (source_uri.rfind("perow://site-settings", 0) == 0 ||
                (msg.rfind("site-pref-set:", 0) == 0 && source_uri.rfind("perow://page-info", 0) == 0))) {
        // Site settings page. The host must be one the page lists (one we store); the kind and value are checked per kind.
        // Page info may set, not clear, and only for the site it was opened for (page_facts::may_choose).
        const bool from_page_info = source_uri.rfind("perow://page-info", 0) == 0;
        const bool clearing = msg.rfind("site-pref-clear:", 0) == 0;
        std::map<std::string, std::string> f;
        if (!json_string_members(msg.substr(clearing ? 16 : 14), f)) return;
        const std::string host = f.count("host") ? f["host"] : std::string();
        if (from_page_info) {
            if (!page_facts::may_choose(host, SitePrefs::host_of(g_page_info_target),
                                        g_page_info_private || app->config_.tor_whole_browser, f.count("kind") ? f["kind"] : std::string())) return;
            // What other windows stored comes first, so that "Ask" chosen here also undoes an "Allow" stored there.
            if (!g_site_prefs_path.empty()) g_site_prefs.refresh(g_site_prefs_path);
        }
        const auto known = g_site_prefs.hosts();
        if (host.empty() || host.size() > 253 || (!from_page_info && std::find(known.begin(), known.end(), host) == known.end())) return;
        std::string what_changed;
        if (clearing) {
            g_site_prefs.clear(host);
            what_changed = "cleared";
        } else {
            const std::string kind = f.count("kind") ? f["kind"] : std::string();
            const std::string value = f.count("value") ? f["value"] : std::string();
            if (kind == "zoom") {
                if (value.empty() || value.size() > 3 || value.find_first_not_of("0123456789") != std::string::npos) return;
                const int pct = std::stoi(value);
                if (pct < 50 || pct > 250) return;
                g_site_prefs.set_zoom(host, pct / 100.0);
            } else if (kind == "camera" || kind == "microphone" || kind == "location" || kind == "notifications" ||
                       kind == "popups" || kind == "autoplay") {
                if (value != "ask" && value != "allow" && value != "block") return;
                g_site_prefs.set_permission(host, kind, value == "allow" ? Perm::Allow : value == "block" ? Perm::Block : Perm::Ask);
            } else if (kind == "user_agent") {
                if (value == "default") g_site_prefs.set_user_agent(host, "");
                else if (const UaPreset* up = find_ua_preset(value)) g_site_prefs.set_user_agent(host, up->ua);
                else return;
            } else if (kind == "reader") {
                if (value != "1" && value != "0") return;
                g_site_prefs.set_reader_default(host, value == "1");
            } else if (kind == "hidden") {
                if (value != "clear") return;
                g_site_prefs.clear_hidden_selectors(host);
            } else {
                return;
            }
            what_changed = kind;
        }
        site_prefs_save();
        // Open tabs on that site follow now (zoom, user agent, pop-ups, autoplay); the rest applies on the next load.
        for (const auto& t : app->tabs_) {
            if (!t->web_view || t->udp || t->isolated || t->tor_enabled || app->config_.tor_whole_browser) continue;
            if (SitePrefs::host_of(t->uri) != host) continue;
            const std::optional<double> z = g_site_prefs.zoom(host);
            t->zoom_level = std::clamp(z ? *z : app->config_.default_zoom, 0.5, 2.5);
            webkit_web_view_set_zoom_level(t->web_view, std::clamp(t->zoom_level * app->config_.ui_scale, 0.5, 3.0));
            apply_site_view_settings(t->web_view, t->uri, false, false, app->build_user_agent(), app->config_.allow_popups);
        }
        if (app->current_tab_) keys_zoom_chip_set(app->current_tab_->zoom_level, app->config_.default_zoom);  // [keys] B60
        app->show_status_toast("Site settings for " + host + ": " + what_changed + (what_changed == "user_agent" ? " (reload the site to use it)" : ""), 4000);
    } else if (trusted && (msg.rfind("session-save:", 0) == 0 || msg.rfind("session-open:", 0) == 0 || msg.rfind("session-delete:", 0) == 0) &&
               source_uri.rfind("perow://sessions", 0) == 0) {
        const size_t colon = msg.find(':');
        const std::string verb = msg.substr(0, colon);
        std::map<std::string, std::string> f;
        if (msg.size() > 1024 || !json_string_members(msg.substr(colon + 1), f) || !f.count("name")) return;
        const std::string name = sanitize_session_name(f["name"]);
        if (name.empty()) { app->show_status_toast("Give the session a name first.", 4000); return; }
        const std::string dir = sessions_dir();
        if (verb == "session-save") {
            std::vector<SessionTab> tabs;
            for (const auto& t : app->tabs_) {
                if (!t->web_view || t->isolated || t->tor_enabled || t->udp) continue;
                if (!session_url_ok(t->uri)) continue;
                tabs.push_back({t->uri, t->title.size() > 300 ? t->title.substr(0, 300) : t->title, t->pinned});
            }
            if (tabs.empty()) { app->show_status_toast("There are no web tabs to save yet.", 4000); return; }
            // The page asks from the list it loaded; a session saved by another window since then is not in it.
            if (!f.count("replace") && session_edit::stored(dir, name)) {
                app->show_status_toast("Not saved: another window has just saved a session named \"" + name + "\". Save again to replace it.", 6000);
                return;
            }
            app->show_status_toast(save_named_session(dir, name, tabs) ? "Saved session \"" + name + "\" (" + std::to_string(tabs.size()) + " tabs)"
                                                                      : std::string("The session could not be saved."), 4000);
        } else {
            const auto known = list_sessions(dir);
            if (std::find(known.begin(), known.end(), name) == known.end()) return;
            if (verb == "session-delete") {
                if (delete_session(dir, name)) app->show_status_toast("Deleted session \"" + name + "\"", 3000);
            } else {
                size_t opened = 0;
                app->life_lazy_open_ = true;  // [life] A76: the first tab loads, the others when first selected
                for (const auto& st : load_named_session(dir, name)) {
                    if (opened >= 100) break;
                    if (!session_url_ok(st.url)) continue;
                    BrowserTab* nt = app->open_tab(st.url, opened == 0);
                    if (nt && st.pinned) app->set_tab_pinned(nt, true, false);
                    ++opened;
                }
                app->life_lazy_open_ = false;
                app->show_status_toast(opened ? "Opened session \"" + name + "\" (" + std::to_string(opened) + " tabs)" : std::string("That session has no tabs to open."), 4000);
            }
        }
    } else if (trusted && (msg.rfind("tabs-select:", 0) == 0 || msg.rfind("tabs-close:", 0) == 0 || msg.rfind("tabs-bookmark:", 0) == 0) &&
               source_uri.rfind("perow://tabs", 0) == 0) {
        // All open tabs: the numbers only select among this window's tabs; the tab showing the page is never one of them.
        const auto tab_of = [app, sender](uint64_t id) -> BrowserTab* {
            for (const auto& t : app->tabs_) if (t->tab_id == id && t.get() != sender) return t.get();
            return nullptr;
        };
        if (msg.rfind("tabs-select:", 0) == 0) {
            const std::vector<uint64_t> ids = tabs_page::parse_ids(msg.substr(12), 1);
            if (ids.empty()) return;
            if (BrowserTab* t = tab_of(ids[0])) app->select_tab(t);
            else app->load_uri_in_tab(sender, "perow://tabs/");  // that tab is gone: a new list drops its row
        } else if (msg.rfind("tabs-close:", 0) == 0) {
            std::vector<BrowserTab*> doomed;  // collect first: closing changes tabs_
            for (const uint64_t id : tabs_page::parse_ids(msg.substr(11))) if (BrowserTab* t = tab_of(id)) doomed.push_back(t);
            for (BrowserTab* t : doomed) if (app->tab_alive(t)) app->close_tab(t);
        } else {
            const tabs_page::SavePayload save = tabs_page::parse_save_payload(msg.substr(14));
            if (!save.ok) return;
            size_t saved = 0, already = 0;
            for (auto id = save.ids.rbegin(); id != save.ids.rend(); ++id) {  // new bookmarks go first: keeps the list order
                BrowserTab* t = tab_of(*id);
                if (!t || t->isolated || t->tor_enabled || t->udp || app->config_.tor_whole_browser) continue;
                const std::string url = life_session_address(t);
                if (!is_web_uri(url)) continue;
                if (app->bookmarks_.find_equivalent(url)) { ++already; continue; }
                const std::string& title = !t->custom_title.empty() ? t->custom_title : t->title;
                app->bookmarks_.add_or_update_page(url, title == "New Tab" ? std::string() : title);
                app->bookmarks_.move_to_folder(url, save.folder);
                ++saved;
            }
            if (saved) app->bookmarks_changed();
            app->show_status_toast(tabs_page::saved_message(saved, already), 4000);
        }
    } else if (trusted && msg.rfind("cookie-delete:", 0) == 0 && source_uri.rfind("perow://cookies", 0) == 0) {
        // Cookie manager: the site and name only select among the cookies the manager itself lists.
        std::map<std::string, std::string> f;
        // A cookie name can be long. No "name" member means the whole site; an empty name is a cookie without a name.
        constexpr size_t kMax = 16 * 1024;
        if (msg.size() > kMax || !json_string_members(msg.substr(14), f, kMax) || !f.count("domain")) return;
        const std::string site = cookie_site_key(f["domain"].c_str());
        const bool one = f.count("name") != 0;
        const std::string name = one ? f["name"] : std::string();
        if (site.empty() || site.size() > 253) return;
        WebKitCookieManager* cm = app->wdm_ ? webkit_website_data_manager_get_cookie_manager(app->wdm_) : nullptr;
        if (!cm) return;
        struct Ctx { BrowserApp* app; WebKitCookieManager* cm; std::string site, name; bool one; std::shared_ptr<std::atomic<bool>> alive; };
        webkit_cookie_manager_get_all_cookies(cm, nullptr, +[](GObject*, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> c(static_cast<Ctx*>(d));
            GError* err = nullptr;
            GList* list = webkit_cookie_manager_get_all_cookies_finish(c->cm, res, &err);
            if (err) g_error_free(err);
            // One cookie: prefer the one on exactly that domain, else any on the site. A whole site: every cookie under it.
            bool exact = false;
            if (c->one)
                for (GList* l = list; l; l = l->next) {
                    auto* ck = static_cast<SoupCookie*>(l->data);
                    if (cookie_site_key(soup_cookie_get_domain(ck)) == c->site && c->name == (soup_cookie_get_name(ck) ? soup_cookie_get_name(ck) : "")) exact = true;
                }
            int removed = 0;
            for (GList* l = list; l; l = l->next) {
                auto* ck = static_cast<SoupCookie*>(l->data);
                const std::string key = cookie_site_key(soup_cookie_get_domain(ck));
                const bool hit = !c->one ? cookie_domain_under(key, c->site)
                                                 : (exact ? key == c->site : cookie_domain_under(key, c->site)) &&
                                                       c->name == (soup_cookie_get_name(ck) ? soup_cookie_get_name(ck) : "");
                if (hit && c->alive && c->alive->load()) {
                    webkit_cookie_manager_delete_cookie(c->cm, ck, nullptr, nullptr, nullptr);
                    ++removed;
                }
                soup_cookie_free(ck);
            }
            g_list_free(list);
            if (!c->alive || !c->alive->load()) return;
            c->app->update_privacy_badge();
            // The page reloaded as soon as it posted, maybe before the deletes ran: show the list again.
            for (const auto& t : c->app->tabs_) if (t->web_view && t->uri.rfind("perow://cookies", 0) == 0) c->app->load_uri_in_tab(t.get(), "perow://cookies/");
            c->app->show_status_toast(removed ? "Deleted " + std::to_string(removed) + (removed == 1 ? " cookie" : " cookies") + " of " + c->site
                                              : std::string("No matching cookie found."), 3500);
        }, new Ctx{app, cm, site, name, one, app_alive_flag()});
    } else if (trusted && msg.rfind("clear-site-data:", 0) == 0 && source_uri.rfind("perow://page-info", 0) == 0) {
        // Page info button: only the site this page was opened for, and only a tab that still shows it.
        std::map<std::string, std::string> f;
        if (!json_string_members(msg.substr(16), f) || !f.count("host")) return;
        const std::string host = SitePrefs::host_of(g_page_info_target);
        if (host.empty() || f["host"] != host) return;
        // A tab that uses the normal store comes first; an isolated or Tor tab only when no other shows the site.
        BrowserTab* hit = nullptr;
        BrowserTab* apart = nullptr;
        for (const auto& t : app->tabs_) {
            if (!t->web_view || t->udp || SitePrefs::host_of(t->uri) != host) continue;
            if (!t->own_wdm && !t->isolated && !t->tor_enabled) { hit = t.get(); break; }
            if (!apart) apart = t.get();
        }
        if (!hit) hit = apart;
        if (!hit) { app->show_status_toast("Open " + host + " in a tab first, then delete its data.", 5000); return; }
        app->delete_site_data_for_tab(hit, true);
    } else if (trusted && msg.rfind("clear-data:", 0) == 0 && source_uri.rfind("perow://clear-data", 0) == 0) {
        // Delete browsing data page: the payload is checked against the page's own item and range names first.
        const std::string payload = msg.substr(11);
        if (payload.size() > 512 || !valid_clear_data_payload(payload)) return;
        passkeys::Json j;
        if (!passkeys::json_parse(payload, j, 8)) return;
        const passkeys::Json* items = j.find("items");
        const passkeys::Json* range = j.find("range");
        if (!items || !range) return;
        std::set<std::string> what;
        for (const auto& it : items->items) what.insert(it.string);
        int64_t span_s = 0;  // 0 = everything
        if (range->string == "hour") span_s = 3600;
        else if (range->string == "day") span_s = 86400;
        else if (range->string == "week") span_s = 7 * 86400;
        const int64_t now_s = static_cast<int64_t>(std::time(nullptr));
        const int64_t since = span_s > 0 ? now_s - span_s : 0;
        if (what.count("history")) { app->privacy_.clear_history_since(since); g_history_titles.keep_only(app->privacy_.history()); }  // [fix4] 3
        if (what.count("history") && span_s == 0) {  // [fix] item 9: the saved tab groups go with the history of everything
            std::error_code gec;
            fs::remove(fs::path(UserConfig::data_root_dir()) / "open-tab-groups.txt", gec);
        }
        if (what.count("history")) clear_autosaves(sessions_dir());  // [gaps] A59: the autosaves hold open-tab addresses: they go with history
        if (what.count("closed_tabs")) {
            if (span_s > 0) g_closed_tabs.clear_since(since); else g_closed_tabs.clear();
            closed_tabs_save();
        }
        if (what.count("downloads")) {
            // The list keeps no times: finished, failed and cancelled rows go whatever the range; running ones stay.
            port::drop_finished_downloads(app->downloads_);
            app->update_downloads_button();
            if (g_downloads_push) g_downloads_push(true);
        }
        if (what.count("cookies")) gtk_kept::forget_all(app->config_, app->privacy_.saved_dir());
        if (app->wdm_) {
            const GTimeSpan span_us = static_cast<GTimeSpan>(span_s) * 1000000;
            if (what.count("cookies"))
                webkit_website_data_manager_clear(
                    app->wdm_,
                    static_cast<WebKitWebsiteDataTypes>(WEBKIT_WEBSITE_DATA_COOKIES | WEBKIT_WEBSITE_DATA_LOCAL_STORAGE |
                        WEBKIT_WEBSITE_DATA_SESSION_STORAGE | WEBKIT_WEBSITE_DATA_INDEXEDDB_DATABASES |
                        WEBKIT_WEBSITE_DATA_WEBSQL_DATABASES | WEBKIT_WEBSITE_DATA_SERVICE_WORKER_REGISTRATIONS),
                    span_us, nullptr, nullptr, nullptr);
            if (what.count("cache"))
                webkit_website_data_manager_clear(app->wdm_, WEBKIT_WEBSITE_DATA_ALL_CACHES, span_us, nullptr, nullptr, nullptr);
        }
        app->update_privacy_badge();
        app->show_status_toast("Cleared", 4000);
    } else if (msg == "dl_open_dir:") {
        app->show_status_toast("Downloads folder: " + platform::downloads_dir().string(), 7500);
    } else if (msg.rfind("site_save:", 0) == 0 || msg.rfind("site_remove:", 0) == 0 || msg == "site_clear_all:") {
        // Settings -> Privacy -> "Stay signed in".
        WebKitCookieManager* cm = app->wdm_ ? webkit_website_data_manager_get_cookie_manager(app->wdm_) : nullptr;
        std::string message;
        if (msg == "site_clear_all:") {
            message = gtk_kept::clear_list(app->config_, app->privacy_);
        } else {
            const bool on = msg.rfind("site_save:", 0) == 0;
            const std::string host = trim_ws(msg.substr(on ? 10 : 12));
            if (host.empty()) return;
            message = gtk_kept::set_site(app->config_, app->privacy_, cm, site_modes::base_domain(host), on);
        }
        if (app->privacy_panel_ && gtk_widget_is_visible(app->privacy_panel_)) app->render_privacy_panel();
        if (app->current_tab_ && app->current_tab_->uri.rfind("perow://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "perow://settings/?tab=privacy");
        app->show_status_toast(message, 5000);
    } else if (trusted && msg.rfind("history-remove:", 0) == 0) {
        const std::string url = extract_json_string_field(msg.substr(15), "url");
        if (!url.empty()) { app->privacy_.remove_history_entry(url); g_history_titles.keep_only(app->privacy_.history()); }  // [fix4] 3
    } else if (msg == "history_clear:") {
        app->privacy_.clear_history();
        g_history_titles.keep_only(app->privacy_.history());  // [fix4] 3
        if (app->current_tab_ && app->current_tab_->uri.rfind("perow://history", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "perow://history/");
        app->show_status_toast("HISTORY CLEARED");
    } else if (trusted && msg.rfind("passkey_delete:", 0) == 0 && source_uri.rfind("perow://passkeys", 0) == 0) {
        // ==================== PASSKEYS AND PASSWORD VAULT ====================
        const std::string cred_id = msg.substr(15);
        std::string err;
        bool ok = !cred_id.empty() && cred_id.size() <= 200 && app->passkeys_ && app->passkeys_->remove(cred_id, &err);
        app->show_status_toast(ok ? "PASSKEY DELETED" : ("PASSKEY NOT DELETED: " + (err.empty() ? std::string("unknown error") : err)));
        app->load_uri_in_tab(sender, "perow://passkeys/");
    } else if (trusted && msg == "ai_open_tab" && source_uri.rfind("perow://ai", 0) == 0) {
        // "Open in a tab" of the AI panel: close the drop-down and show the full page.
        app->close_ai_panel();
        app->open_ai_page();
    } else if (trusted && msg.rfind("ai_", 0) == 0 && source_uri.rfind("perow://ai", 0) == 0) {
        app->handle_ai_message(sender, std::move(msg));
    } else if (trusted && msg.rfind("vault_", 0) == 0 && source_uri.rfind("perow://passwords", 0) == 0) {
        app->handle_vault_message(msg);
        Vault::wipe(msg);
    } else if (trusted && (msg.rfind("totp-refresh:", 0) == 0 || msg.rfind("totp-set:", 0) == 0 || msg == "vault-export") &&
               source_uri.rfind("perow://passwords", 0) == 0) {
        // Two-factor codes and the password export. Secrets stay out of logs, page HTML and toasts; every copy is wiped.
        if (!app->vault_ || !app->config_.password_manager_enabled || !app->vault_->unlocked()) {
            if (msg != "vault-export" && msg.rfind("totp-refresh:", 0) == 0) return;  // a code request simply gets no answer
            app->show_status_toast("Unlock the vault first.", 4000);
            Vault::wipe(msg);
            return;
        }
        if (msg == "vault-export") {
            std::vector<VaultEntry> all;
            if (!app->vault_->load(all)) { app->show_status_toast("The vault could not be read.", 4000); return; }
            std::string csv = export_vault_csv(all);
            Vault::wipe(all);
            GtkFileChooserNative* dlg = gtk_file_chooser_native_new("Export passwords", reinterpret_cast<GtkWindow*>(app->window_),
                                                                    1 /* GTK_FILE_CHOOSER_ACTION_SAVE */, "_Save", "_Cancel");
            auto* chooser = reinterpret_cast<GtkFileChooser*>(dlg);
            gtk_file_chooser_set_do_overwrite_confirmation(chooser, 1);
            gtk_file_chooser_set_current_name(chooser, "perow-passwords.csv");
            std::string picked;
            if (gtk_native_dialog_run(reinterpret_cast<GtkNativeDialog*>(dlg)) == -3 /* GTK_RESPONSE_ACCEPT */) {
                if (gchar* n = gtk_file_chooser_get_filename(chooser)) { picked = n; g_free(n); }
            }
            g_object_unref(dlg);
            if (!picked.empty()) {
                // Owner-only from the first byte: created 0600, and an existing file is cut and set to 0600 too.
                const int fd = ::open(picked.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
                bool ok = fd >= 0;
                if (ok) {
                    ok = ::fchmod(fd, 0600) == 0;
                    size_t off = 0;
                    while (ok && off < csv.size()) {
                        const ssize_t n = ::write(fd, csv.data() + off, csv.size() - off);
                        if (n <= 0) ok = false; else off += static_cast<size_t>(n);
                    }
                    ok = (::close(fd) == 0) && ok;
                }
                app->show_status_toast(ok ? "Passwords exported (plain text, keep the file safe)." : "The passwords could not be exported.", 6000);
            }
            Vault::wipe(csv);
            return;
        }
        const bool setting = msg.rfind("totp-set:", 0) == 0;
        if (msg.size() > 2048) { Vault::wipe(msg); return; }
        passkeys::Json j;
        std::string id, secret;
        const bool parsed = passkeys::json_parse(msg.substr(setting ? 9 : 13), j, 4) && j.is_object();
        if (parsed) {
            const passkeys::Json* ji = j.find("id");
            if (ji && ji->is_string()) id = ji->string;
            if (setting) if (const passkeys::Json* js = j.find("secret")) if (js->is_string()) secret = js->string;
        }
        wipe_json_secrets(j);
        Vault::wipe(msg);
        if (id.empty() || id.size() > 128) { Vault::wipe(secret); return; }
        if (!setting) {
            std::string code = app->vault_->totp_now(id, static_cast<int64_t>(std::time(nullptr)));
            const std::string js = code.empty() ? std::string() : build_totp_code_js(id, code, totp_seconds_left(std::time(nullptr)));
            Vault::wipe(code);
            if (!js.empty() && sender && sender->web_view)
                webkit_web_view_evaluate_javascript(sender->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
            return;
        }
        if (secret.size() > 1024) { Vault::wipe(secret); return; }
        const bool ok = app->vault_->set_totp(id, secret);
        const bool removing = secret.empty();
        Vault::wipe(secret);
        app->show_status_toast(ok ? (removing ? "2FA SECRET REMOVED" : "2FA SECRET SAVED")
                                  : "NOT A VALID 2FA SECRET (only 6-digit, 30 s codes are supported)", 5000);
        for (const auto& t : app->tabs_)
            if (t->web_view && t->uri.rfind("perow://passwords", 0) == 0) app->load_uri_in_tab(t.get(), "perow://passwords/");
    } else if (trusted && msg == "pwm_toggle" && (source_uri.rfind("perow://extensions", 0) == 0 ||
                                                  source_uri.rfind("perow://settings", 0) == 0)) {
        app->toggle_password_manager();
    } else if (trusted && (msg.rfind("import_run:", 0) == 0 || msg.rfind("import_csv:", 0) == 0) &&
               source_uri.rfind("perow://import", 0) == 0) {
        app->handle_import_message(msg);
        Vault::wipe(msg);
    } else if (msg.rfind("account_sync:", 0) == 0) {
        // ==================== ACCOUNT SIGN-IN AND SIGN-OUT ====================
        std::string payload = msg.substr(13);
        std::string u = strip_ctrl_chars(trim_ws(extract_json_string_field(payload, "username")));
        std::string tok = strip_ctrl_chars(trim_ws(extract_json_string_field(payload, "token")));
        std::string orig = strip_ctrl_chars(trim_ws(extract_json_string_field(payload, "api_origin")));
        int karma = extract_json_int_field(payload, "karma", app->account_.karma);
        if (!u.empty() && !tok.empty()) {
            app->account_.username = u;
            app->account_.token = tok;
            app->account_.karma = karma;
            if (!orig.empty() && orig.rfind("https://", 0) == 0) app->account_.api_origin = orig;
            save_account_session(app->account_, UserConfig::data_root_dir());
            app->apply_ai_settings();
            app->sync_theme_to_webviews();
            app->sync_account_to_project_origins();
            if (app->current_tab_ && app->current_tab_->uri.rfind("perow://account", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "perow://account/");
            else if (app->current_tab_ && app->current_tab_->uri.rfind("perow://settings", 0) == 0)
                app->load_uri_in_tab(app->current_tab_, "perow://settings/?tab=account");
            app->show_status_toast("SIGNED IN UNIFIED ACCOUNT -> @" + app->account_.username, 6000);
        }
    } else if (msg == "account_signout:") {
        app->account_ = AccountSession{};
        app->apply_ai_settings();
        clear_account_session(UserConfig::data_root_dir());
        for (const auto& t : app->tabs_) {
            if (!t->web_view) continue;
            const char* wu = webkit_web_view_get_uri(t->web_view);
            std::string wo = wu ? origin_of_url(wu) : "";
            if (wo == allowed_proj_origin || (wu && std::string(wu).rfind("perow://", 0) == 0)) {
                webkit_web_view_evaluate_javascript(
                    t->web_view,
                    "try{localStorage.removeItem('horeyeus_comm_token');window.__HOREYEUS_ACCOUNT__={signedIn:false,username:'',karma:0};}catch(_){}",
                    -1, nullptr, nullptr, nullptr, nullptr, nullptr);
            }
        }
        app->sync_theme_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("perow://account", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "perow://account/");
        else if (app->current_tab_ && app->current_tab_->uri.rfind("perow://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "perow://settings/?tab=account");
        app->show_status_toast("SIGNED OUT OF UNIFIED ACCOUNT");
    } else if (msg.rfind("cfg_auto_update:", 0) == 0) {
        // ==================== SETTINGS TOGGLES (cfg_*) ====================
        app->config_.auto_update_enabled = (msg.substr(16) == "1");
        app->config_.save();
        app->show_status_toast(std::string("AUTO-UPDATE LAUNCHER -> ") + (app->config_.auto_update_enabled ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_strict_trk:", 0) == 0) {
        app->config_.strict_tracker_block_on_start = (msg.substr(15) == "1");
        app->config_.save();
        app->show_status_toast(std::string("STRICT 3P TRACKER BLOCK -> ") + (app->config_.strict_tracker_block_on_start ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_hardware:",0)==0) {
        app->config_.hardware_acceleration=msg.substr(13)=="1";app->config_.save();
        app->sync_media_settings_to_webviews();
        app->show_status_toast(std::string("HARDWARE ACCELERATION -> ") + (app->config_.hardware_acceleration ? "ON" : "OFF (default)"));
    } else if (msg.rfind("cfg_cleantrack:",0)==0) {
        app->config_.strip_tracking_params=msg.substr(15)=="1";app->config_.save();
        app->show_status_toast(std::string("STRIP TRACKING PARAMS -> ") + (app->config_.strip_tracking_params ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_engage:",0)==0) {
        app->config_.engagement_badges_enabled=msg.substr(11)=="1";app->config_.save();
        app->show_status_toast(std::string("HOME PROGRESS AND BADGES -> ") + (app->config_.engagement_badges_enabled ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_debuglogs:", 0) == 0) {
        if (app->ai_bridge_) app->ai_bridge_->set_debug_logs(msg.substr(14) == "1");
    } else if (msg.rfind("cfg_suganim:",0)==0) {
        app->config_.suggestion_animation_enabled=msg.substr(12)=="1";app->config_.save();
        app->apply_theme_css();  // the suggestion-row fade lives in the theme CSS
        app->show_status_toast(std::string("ANIMATE SUGGESTIONS -> ") + (app->config_.suggestion_animation_enabled ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_websug:",0)==0) {
        app->config_.web_suggestions_enabled=msg.substr(11)=="1";app->config_.save();
        app->show_status_toast(std::string("LIVE SEARCH SUGGESTIONS -> ") + (app->config_.web_suggestions_enabled ? "ON" : "OFF"));
    } else if (msg.rfind("websug:",0)==0) {
        // Start page search box: same live suggestions as the address bar (trusted perow:// page with the
        // bridge token only; refused when the setting is off or Tor mode is on).
        const std::string typed = msg.substr(7);
        if (!web_suggest_wanted(app->config_, typed, sender->tor_enabled) || !should_query_web_suggest(typed, sender->tor_enabled || sender->isolated)) return;
        struct WebMsg { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; BrowserTab* tab; std::string typed; std::vector<std::string> web; };
        auto alive = app_alive_flag();
        const std::string engine = app->config_.search_engine;
        BrowserTab* tab = sender;
        std::thread([app, alive, tab, typed, engine]() {
            std::vector<std::string> web = fetch_web_suggestions(engine, typed, 8);
            if (web.empty()) return;
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<WebMsg> m(static_cast<WebMsg*>(d));
                if (!m->alive || !m->alive->load()) return 0;
                for (const auto& t : m->app->tabs_) {  // the tab may be closed by now: only compare the pointer
                    if (t.get() != m->tab) continue;
                    const char* uri = t->web_view ? webkit_web_view_get_uri(t->web_view) : nullptr;
                    if (!uri || std::string(uri).rfind("perow://", 0) != 0 || t->udp) return 0;
                    if (!web_suggest_wanted(m->app->config_, m->typed, t->tor_enabled) || !should_query_web_suggest(m->typed, t->tor_enabled || t->isolated)) return 0;
                    const std::string js = home_web_suggest_reply_js(m->typed, m->web);
                    webkit_web_view_evaluate_javascript(t->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                    return 0;
                }
                return 0;
            }, new WebMsg{app, alive, tab, typed, std::move(web)});
        }).detach();
    } else if (msg.rfind("cfg_winbtn:",0)==0) {
        app->config_.linux_window_buttons=msg.substr(11)=="1";app->config_.save();
        app->show_status_toast(std::string("WINDOW BUTTONS -> ") + (app->config_.linux_window_buttons ? "ON" : "OFF"));
    } else if (trusted && msg.rfind("password-generate:", 0) == 0 && source_uri.rfind("perow://passwords", 0) == 0) {
        // The passwords page: {"length":N,"symbols":bool}; the answer goes to window.__pwGenerated of the asking tab.
        const std::string payload = msg.substr(18);
        if (payload.size() > 200) return;
        const int len = std::clamp(extract_json_int_field(payload, "length", 20), 8, 64);
        const bool symbols = payload.find("\"symbols\":false") == std::string::npos;
        TabExtra& ex = tab_extra(sender->web_view);
        const int64_t now_ms = g_get_monotonic_time() / 1000;
        if (now_ms - ex.last_pw_ms < 150) return;
        ex.last_pw_ms = now_ms;
        std::string pw = generate_password(static_cast<size_t>(len), symbols);
        if (pw.size() != static_cast<size_t>(len)) { app->show_status_toast("Could not make a password: no secure random source."); return; }
        const std::string js = "window.__pwGenerated&&window.__pwGenerated(" + content_scripts_detail::js_literal(pw) + ")";
        webkit_web_view_evaluate_javascript(sender->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        std::fill(pw.begin(), pw.end(), '\0');
    } else if (trusted && msg.rfind("history-export:", 0) == 0 && source_uri.rfind("perow://history", 0) == 0) {
        const std::string kind = msg.substr(15);
        if (kind != "csv" && kind != "html") return;
        const std::string data = kind == "csv" ? app->privacy_.export_history_csv() : app->privacy_.export_history_html();
        const std::string picked = choose_file_path(app->window_, "Export history", true, "perow-history." + kind, false);
        if (picked.empty()) return;
        app->show_status_toast(write_private_file(picked, data) ? "History exported." : "The history could not be exported.", 5000);
    } else if (trusted && msg.rfind("import-bookmarks-html", 0) == 0 && source_uri.rfind("perow://import", 0) == 0) {
        // A bookmarks file of another browser (Netscape HTML): read as text; data_import::apply_bookmarks_html keeps http(s)/ftp/file links in the folder "Imported" and says what it did.
        const std::string picked = choose_file_path(app->window_, "Import bookmarks", false, "", true);
        auto answer = [&](const std::string& text) {
            const std::string js = "window.__importDone&&window.__importDone(" + content_scripts_detail::js_literal(text) + ")";
            webkit_web_view_evaluate_javascript(sender->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        };
        if (picked.empty()) { answer(""); return; }  // chooser cancelled: the page leaves its "Importing" state
        std::error_code ec;
        const auto size = fs::is_regular_file(picked, ec) ? fs::file_size(picked, ec) : static_cast<uintmax_t>(-1);
        if (ec || size > 8u * 1024 * 1024) { answer("That file is not a bookmarks file or is larger than 8 MB."); return; }
        std::ifstream in(picked, std::ios::binary);
        std::string html((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::string result = data_import::apply_bookmarks_html(html, app->bookmarks_);
        app->bookmarks_changed();
        answer(result);
    } else if (trusted && msg.rfind("set-default-browser", 0) == 0) {
        // xdg-settings with fixed arguments, only for a desktop file this installation really has; the answer is a toast.
        const std::string id = installed_desktop_id();
        if (id.empty()) { app->show_status_toast("No installed launcher was found, so the system default was not changed.", 6000); return; }
        auto alive = app_alive_flag();
        std::thread([app, alive, id]() {
            std::string ignored, current;
            run_capture({"xdg-settings", "set", "default-web-browser", id}, ignored, 8000);
            const bool ok = run_capture({"xdg-settings", "get", "default-web-browser"}, current, 5000) && trim_ws(current) == id;
            struct R { BrowserApp* app; std::shared_ptr<std::atomic<bool>> alive; bool ok; };
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<R> r(static_cast<R*>(d));
                if (r->alive && r->alive->load()) r->app->show_status_toast(r->ok ? "PEROW is now your default browser" : "Your system did not accept it", 6000);
                return 0;
            }, new R{app, alive, ok});
        }).detach();
    } else if (msg.rfind("cfg_gestures:", 0) == 0) {
        // [save] A81: the Settings switch for mouse gestures. [fix] item 1: the host reads the setting on every right-button press,
        // so it applies to every open tab at once; no scripts to rebuild.
        const std::string v = msg.substr(13);
        if (v != "1" && v != "0") return;
        app->config_.mouse_gestures = (v == "1");
        app->config_.save();
        app->show_status_toast(std::string("MOUSE GESTURES -> ") + (app->config_.mouse_gestures ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_autofill:", 0) == 0) {
        const std::string v = msg.substr(13);
        if (v != "1" && v != "0") return;
        app->config_.autofill_enabled = (v == "1");
        app->config_.save();
        app->show_status_toast(std::string("ADDRESS AUTOFILL -> ") + (app->config_.autofill_enabled ? "ON (fill from the menu: Fill address form)" : "OFF"));
    } else if (trusted && msg.rfind("autofill-save:", 0) == 0 && source_uri.rfind("perow://passwords", 0) == 0) {
        // One address profile in config.ini. Only the known keys, strings, control characters dropped, 200 characters each.
        if (!app->config_.autofill_enabled) { app->show_status_toast("Turn on address autofill in Settings first.", 5000); return; }
        std::map<std::string, std::string> f;
        if (msg.size() > 4200 || !json_string_members(msg.substr(14), f)) return;
        std::string json = "{";
        size_t kept = 0;
        for (const char* key : {"name", "email", "phone", "street", "city", "postcode", "country"}) {
            auto it = f.find(key);
            if (it == f.end()) continue;
            std::string clean;
            for (unsigned char ch : it->second) if (ch >= 0x20 && ch != 0x7F) clean.push_back(static_cast<char>(ch));
            clean = trim_ws(clean);
            if (clean.size() > 200) { clean.resize(200); while (!clean.empty() && (static_cast<unsigned char>(clean.back()) & 0xC0) == 0x80) clean.pop_back(); }
            if (clean.empty()) continue;
            json += std::string(kept ? "," : "") + "\"" + key + "\":" + content_scripts_detail::js_literal(clean);
            ++kept;
        }
        json += "}";
        if (!kept) json.clear();
        if (!UserConfig::valid_autofill_profile(json)) return;
        app->config_.autofill_profile = json;
        app->config_.save();
        app->show_status_toast(kept ? "ADDRESS SAVED" : "ADDRESS CLEARED");
    } else if (trusted && (msg == "autofill-delete" || msg == "autofill-delete:") && source_uri.rfind("perow://passwords", 0) == 0) {
        app->config_.autofill_profile.clear();
        app->config_.save();
        app->show_status_toast("ADDRESS DELETED");
    } else if (msg.rfind("cfg_smooth_scroll:", 0) == 0) {
        const std::string v = msg.substr(18);
        if (v != "1" && v != "0") return;
        app->config_.smooth_scrolling = (v == "1");
        app->config_.save();
        app->sync_media_settings_to_webviews();  // every view's WebKitSettings, now
        app->show_status_toast(std::string("SMOOTH SCROLLING -> ") + (app->config_.smooth_scrolling ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_min_font:", 0) == 0) {
        const std::string v = msg.substr(13);
        if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return;
        app->config_.min_font_size = UserConfig::clamp_min_font_size(std::stoll(v));
        app->config_.save();
        app->sync_media_settings_to_webviews();
        app->show_status_toast(app->config_.min_font_size ? "SMALLEST TEXT SIZE -> " + std::to_string(app->config_.min_font_size) + " px" : std::string("SMALLEST TEXT SIZE -> OFF"));
    } else if (msg.rfind("cfg_bmbar_mode:", 0) == 0) {
        if (!app->config_.set_bookmarks_bar_mode(msg.substr(15))) return;
        app->config_.save();
        app->apply_bookmarks_bar();
        app->show_status_toast("BOOKMARKS BAR -> " + app->config_.bookmarks_bar_mode_effective());
    } else if (msg.rfind("cfg_unload_minutes:", 0) == 0) {
        const std::string v = msg.substr(19);
        if (v.empty() || v.size() > 3 || v.find_first_not_of("0123456789") != std::string::npos) return;
        const long long n = std::stoll(v);
        if (!UserConfig::valid_unload_idle_minutes(n)) return;
        app->config_.unload_idle_tabs_minutes = static_cast<int>(n);
        app->config_.save();
        app->show_status_toast(n ? "MEMORY SAVER -> UNLOAD TABS AFTER " + std::to_string(n) + " MIN" : std::string("MEMORY SAVER -> OFF"));
    } else if (msg.rfind("cfg_clear_cookies_exit:", 0) == 0) {
        const std::string v = msg.substr(23);
        if (v != "1" && v != "0") return;
        app->config_.clear_cookies_on_exit = (v == "1");
        app->config_.save();
        app->show_status_toast(std::string("CLEAR COOKIES WHEN CLOSING -> ") + (app->config_.clear_cookies_on_exit ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_cookie_keep:", 0) == 0) {
        if (msg.size() > 16 + 8192) return;
        gtk_kept::replace_list(app->config_, app->privacy_,
                               app->wdm_ ? webkit_website_data_manager_get_cookie_manager(app->wdm_) : nullptr, msg.substr(16));
        if (app->current_tab_ && app->current_tab_->uri.rfind("perow://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "perow://settings/?tab=privacy");  // the card shows the list as rows
        app->show_status_toast(app->config_.cookie_keep_sites.empty() ? "KEPT COOKIE SITES -> NONE" : "KEPT COOKIE SITES SAVED");
    } else if (msg == "reload_tabs") {
        // Settings -> Privacy "Reload open tabs": every web page of every window, not built-in pages or goudp:// tabs.
        int n = 0;
        for (const auto& t : app->tabs_) {
            if (!t->web_view || t->udp || !is_web_uri(t->uri) || tab_extra(t->web_view).sleeping) continue;  // an unloaded tab loads when shown
            webkit_web_view_reload(t->web_view);
            ++n;
        }
        app->show_status_toast(n ? "Reloading " + std::to_string(n) + (n == 1 ? " tab" : " tabs") : std::string("No web pages to reload"));
    } else if (msg.rfind("cfg_bmbar:", 0) == 0) {
        app->config_.bookmarks_bar_enabled = msg.substr(10) == "1";
        app->config_.save();
        app->apply_bookmarks_bar();
        app->show_status_toast(std::string("BOOKMARKS BAR -> ") + (app->config_.bookmarks_bar_enabled ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_tab_min:", 0) == 0 || msg.rfind("cfg_tab_close:", 0) == 0) {
        const bool size = msg.rfind("cfg_tab_min:", 0) == 0;
        const std::string value = msg.substr(msg.find(':') + 1);
        if (!(size ? app->config_.set_tab_min_size(value) : app->config_.set_tab_close_button(value))) return;
        app->config_.save();
        app->fit_tabs_to_window();
        app->show_status_toast(size ? "Smallest tab size changed." : "Close button on tabs changed.");
    } else if (msg.rfind("cfg_tab_drag:", 0) == 0) {
        if (!app->config_.set_tab_drag_mode(msg.substr(13))) return;
        app->config_.save();
        app->show_status_toast(app->config_.tab_drag_mode == "off" ? "Tabs now stay in place when dragged." : "Rearranging tabs by dragging changed.");
    } else if (msg.rfind("cfg_autofs:", 0) == 0) {
        app->config_.auto_fullscreen_videos = (msg.substr(11) == "1");
        app->config_.save();
        app->rebuild_user_scripts();
        app->sync_media_settings_to_webviews();
        app->show_status_toast(std::string("AUTO FULL-SCREEN VIDEOS -> ") + (app->config_.auto_fullscreen_videos ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_smooth_media:", 0) == 0) {
        app->config_.smooth_media_playback = (msg.substr(17) == "1");
        app->config_.save();
        app->rebuild_user_scripts();
        app->sync_media_settings_to_webviews();
        app->show_status_toast(std::string("SMOOTH MEDIA PLAYBACK -> ") + (app->config_.smooth_media_playback ? "ON (GPU video & MSE enabled)" : "OFF"));
    } else if (msg == "cfg_theme:cycle") {
        // ==================== THEMES ====================
        app->cycle_theme();
    } else if (msg.rfind("cfg_theme:", 0) == 0) {
        const std::string want = msg.substr(10);
        if (want == "reskin") {
            // Back to the active reskin's own colours (Original falls back to Obsidian).
            app->config_.theme_follows_reskin = true;
            const std::string code = beta::preset_theme_code(app->config_.beta.preset);
            if (!code.empty() && app->config_.import_shared_theme(code, true)) app->set_theme("custom");
            else app->set_theme("obsidian");
        } else {
            app->config_.theme_follows_reskin = false;
            app->set_theme(want);
        }
    } else if (msg.rfind("theme_import:", 0) == 0 || msg.rfind("theme_install:", 0) == 0) {
        const size_t off = (msg.rfind("theme_install:", 0) == 0) ? 14 : 13;
        if (app->config_.import_shared_theme(msg.substr(off), true)) {
            app->set_theme("custom");
            app->show_status_toast("SHARED THEME APPLIED LIVE -> " + app->config_.custom_theme_label, 6000);
        } else {
            app->show_status_toast("Invalid shared theme code or .ptheme format.");
        }
    } else if (msg.rfind("kb_record:", 0) == 0) {
        // ==================== SHORTCUTS AND SITE MODES ====================
        app->start_shortcut_recording(msg.substr(10));
    } else if (const port::SettingResult set = port::apply_setting(msg, app->config_, app->keymap_, app->site_rules_, UserConfig::data_root_dir());
               set.handled) {
        if (set.layout_changed) {  // Settings -> Layout: same steps as switching a reskin
            app->apply_theme_css();
            app->apply_beta_layout();
            app->update_tab_styles();
            for (const auto& t : app->tabs_) app->update_tab_label(t.get());
            app->sync_theme_to_webviews();
        }
        if (set.pages_changed) app->reload_reskin_pages(sender);
        if (msg.rfind("cfg_restore_tabs:", 0) == 0) closed_tabs_save();  // [life] item 1: the closed list follows the setting at once
        if (!set.toast.empty()) app->show_status_toast(set.toast);  // the act route brings the page back redrawn
    } else if (msg.rfind("cfg_engine:", 0) == 0) {
        // ==================== MORE SETTINGS, CONFIG EXPORT AND IMPORT ====================
        app->config_.search_engine = msg.substr(11);
        app->config_.save();
        app->show_status_toast("DEFAULT SEARCH ENGINE -> " + app->config_.search_engine);
    } else if (msg.rfind("cfg_popups:", 0) == 0) {
        app->config_.allow_popups = (msg.substr(11) == "1");
        app->config_.save();
        app->sync_popup_setting_to_webviews();
        app->show_status_toast(std::string("POP-UP WINDOWS -> ") + (app->config_.allow_popups ? "ALLOWED" : "BLOCKED"));
    } else if (msg.rfind("cfg_zoom:", 0) == 0) {
        try {
            double pct = std::stod(msg.substr(9));
            app->config_.default_zoom = std::clamp(pct / 100.0, 0.5, 2.5);
            app->config_.save();
            app->show_status_toast("DEFAULT ZOOM -> " + std::to_string(static_cast<int>(pct)) + "%");
        } catch (...) {}
    } else if (msg.rfind("cfg_homepage:", 0) == 0) {
        std::string hp = trim_ws(msg.substr(13));
        if (!hp.empty()) { app->config_.homepage = hp; app->config_.save(); app->show_status_toast("HOMEPAGE SAVED -> " + hp); }
    } else if (msg.rfind("cfg_tor_port:", 0) == 0) {
        try {
            int p = std::stoi(trim_ws(msg.substr(13)));
            if (p > 0 && p <= 65535) {
                app->config_.tor_socks_port = p;
                app->config_.save();

                if (app->current_tab_ && app->current_tab_->uri.rfind("perow://settings", 0) == 0)
                    app->load_uri_in_tab(app->current_tab_, "perow://settings/");
                app->show_status_toast("TOR SOCKS5 PORT SAVED -> " + std::to_string(p));
            }
        } catch (...) {}
    } else if (msg.rfind("cfg_vim_mode:", 0) == 0) {
        app->config_.vim_mode_enabled = (msg.substr(13) == "1");
        app->config_.save();
        if (app->cmd_toggle_btn_) {
            if (app->config_.vim_mode_enabled) gtk_widget_show(app->cmd_toggle_btn_);
            else { gtk_widget_hide(app->cmd_toggle_btn_); app->close_command_prompt(); }
            app->apply_beta_layout();
        }
        app->rebuild_user_scripts();
        app->sync_theme_to_webviews();
        app->show_status_toast(std::string("VIM ':' MODE -> ") + (app->config_.vim_mode_enabled ? "ON (press : to open command bar)" : "OFF (DEFAULT)"));
    } else if (msg.rfind("cfg_confirm_close:", 0) == 0) {
        app->config_.confirm_close_tabs = (msg.substr(18) == "1");
        app->config_.save();
        app->show_status_toast(std::string("CONFIRM CLOSING MANY TABS -> ") + (app->config_.confirm_close_tabs ? "ON" : "OFF"));
    } else if (trusted && msg == "cfg_reset_defaults" && source_uri.rfind("perow://settings", 0) == 0) {
        // Settings -> Advanced -> Reset settings. Bookmarks, history, passwords and extensions are other files.
        const bool tor_was_on = app->config_.tor_whole_browser;
        app->config_.reset_to_defaults();
        app->config_.save();
        app->apply_theme_css();
        app->rebuild_user_scripts();
        app->sync_theme_to_webviews();
        app->sync_popup_setting_to_webviews();
        app->sync_media_settings_to_webviews();
        app->set_window_scale(app->config_.ui_scale, false);
        app->apply_beta_layout();
        app->apply_bookmarks_bar();
        apply_spell_to_context(app->web_ctx_, app->config_);
        for (const auto& t : app->tabs_) if (t->own_ctx) apply_spell_to_context(t->own_ctx, app->config_);
        filter_list_reload(app->config_);
        for (const auto& t : app->tabs_) {
            if (!t->web_view || t->udp) continue;
            if (t->uri.rfind("perow://", 0) == 0) { webkit_web_view_reload(t->web_view); continue; }
            if (!t->isolated && !t->tor_enabled && SitePrefs::host_of(t->uri).empty() == false && g_site_prefs.zoom(SitePrefs::host_of(t->uri))) continue;
            t->zoom_level = std::clamp(app->config_.default_zoom, 0.5, 2.5);
            webkit_web_view_set_zoom_level(t->web_view, std::clamp(t->zoom_level * app->config_.ui_scale, 0.5, 3.0));
        }
        app->show_status_toast(tor_was_on ? "Settings reset. Tor for the whole browser stays active until you restart." : "Settings reset to the defaults.", 6000);
    } else if (msg.rfind("cfg_ask_download:", 0) == 0) {
        const std::string v = msg.substr(17);
        if (v != "1" && v != "0") return;
        app->config_.ask_download_location = (v == "1");
        app->config_.save();
        app->show_status_toast(std::string("ASK WHERE TO SAVE DOWNLOADS -> ") + (app->config_.ask_download_location ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_startup_url:", 0) == 0) {
        const std::string v = msg.substr(16);
        if (!v.empty() && !UserConfig::valid_startup_url(v)) { app->show_status_toast("That start-up address is not accepted: use http://, https:// or perow://", 6000); return; }
        app->config_.startup_url = v;
        app->config_.startup_pages = v;
        app->config_.save();
        app->show_status_toast(v.empty() ? "START-UP PAGE: the usual start" : "START-UP PAGE SAVED");
    } else if (trusted && msg == "startup-from-tabs" && source_uri.rfind("perow://settings", 0) == 0) {
        std::vector<startup_pages::OpenTab> open;
        for (const auto& t : app->tabs_)
            open.push_back({life_session_address(t.get()), t->isolated || t->tor_enabled || t->udp != nullptr, t.get() == sender});
        const startup_pages::FromTabs got = startup_pages::from_open_tabs(open, app->config_.tor_whole_browser);
        app->show_status_toast(startup_pages::result_text(got.urls.size(), got.candidates));
        if (got.urls.empty()) return;  // the old list stays
        startup_pages::store(app->config_, startup_pages::serialize(got.urls));
        app->config_.save();
        webkit_web_view_reload(sender->web_view);
    } else if (msg.rfind("cfg_spell:", 0) == 0 || msg.rfind("cfg_spell_langs:", 0) == 0) {
        if (msg.rfind("cfg_spell:", 0) == 0) {
            const std::string v = msg.substr(10);
            if (v != "1" && v != "0") return;
            app->config_.spell_check = (v == "1");
        } else {
            if (msg.size() > 200) return;
            app->config_.spell_check_languages = UserConfig::sanitize_spell_languages(msg.substr(16));
        }
        app->config_.save();
        apply_spell_to_context(app->web_ctx_, app->config_);
        for (const auto& t : app->tabs_) if (t->own_ctx) apply_spell_to_context(t->own_ctx, app->config_);
        app->show_status_toast(std::string("SPELL CHECK -> ") + (app->config_.spell_check ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_adblock:", 0) == 0) {
        const std::string v = msg.substr(12);
        if (v != "1" && v != "0") return;
        app->config_.adblock_enabled = (v == "1");
        app->config_.save();
        if (app->config_.adblock_enabled && app->config_.filter_list_path.empty()) app->show_status_toast("Blocking is on: now choose your filter list file below.", 6000);
        filter_list_reload(app->config_);
    } else if (msg.rfind("cfg_filter_list:", 0) == 0) {
        const std::string v = msg.substr(16);
        if (!v.empty() && !UserConfig::valid_filter_list_path(v)) { app->show_status_toast("The filter list needs a full file path (starting with /).", 6000); return; }
        app->config_.filter_list_path = v;
        app->config_.save();
        if (!v.empty() && !app->config_.filter_list_file_exists()) app->show_status_toast("That file does not exist or is not a regular file.", 6000);
        filter_list_reload(app->config_);
    } else if (msg.rfind("cfg_force_dark:", 0) == 0) {
        app->config_.force_dark_web = (msg.substr(15) == "1");
        app->config_.save();
        app->rebuild_user_scripts();
        // Open web tabs follow at once: darken the ones the guard says are light, take the style off the rest.
        for (const auto& t : app->tabs_) {
            if (!t->web_view || t->udp) continue;
            const gchar* tu = webkit_web_view_get_uri(t->web_view);
            if (!tu || !is_web_uri(tu)) continue;
            if (app->config_.force_dark_web) force_dark_apply_to_view(t->web_view);
            else webkit_web_view_evaluate_javascript(t->web_view, force_dark_remove_js().c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        }
        app->show_status_toast(std::string("DARK WEBSITES -> ") + (app->config_.force_dark_web ? "ON" : "OFF"));
    } else if (msg.rfind("cfg_search_keywords:", 0) == 0) {
        // Rows are validated by parse_search_keywords_payload; an empty payload goes back to the built-in keywords ("").
        std::vector<SearchKeyword> list;
        for (const auto& r : parse_search_keywords_payload(msg.substr(20))) list.push_back({r.key, r.name, r.url});
        app->config_.search_keywords = list.empty() ? std::string() : serialize_keywords(list);
        app->config_.save();
        app->show_status_toast(list.empty() ? "SEARCH KEYWORDS -> BUILT-IN" : "SEARCH KEYWORDS SAVED");
    } else if (msg.rfind("top-site-hide:", 0) == 0) {
        const std::string payload = msg.substr(14);
        const std::string host = extract_json_string_field(payload, "host");
        if (!host.empty() && host.size() <= 255) {
            const bool undo = payload.find("\"undo\"") != std::string::npos && payload.find("true", payload.find("\"undo\"")) != std::string::npos;
            if (undo ? app->config_.unhide_top_site(host) : app->config_.hide_top_site(host)) app->config_.save();
        }
    } else if (msg == "cfg_export") {
        app->show_status_toast("CONFIG EXPORTED -> " + app->config_.export_config_to_file(), 8000);
    } else if (msg.rfind("notes_sync:", 0) == 0) {
        if (!ai::save_notes_store_keep_ai(msg.substr(11))) {
            app->show_status_toast("Notes save failed");
        } else {
            // The page learns the stored revision (and what other Notes tabs saved): the sender and every other Notes tab.
            const std::string js = ai::notes_adopt_script();
            if (!js.empty()) {
                webkit_web_view_evaluate_javascript(sender->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                for (const auto& t : app->tabs_)
                    if (t.get() != sender && t->web_view && t->uri.rfind("perow://notes", 0) == 0)
                        webkit_web_view_evaluate_javascript(t->web_view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
            }
        }
    } else if (msg.rfind("notes_save:", 0) == 0) {
        std::string saved = handle_notes_save_file_message(msg.substr(11));
        if (!saved.empty()) app->show_status_toast("SAVED NOTE FILE -> " + saved, 8000);
    } else if (msg.rfind("cfg_import:", 0) == 0) {
        app->config_.import_config_text(msg.substr(11));
        app->config_.save();
        if (app->cmd_toggle_btn_) {
            if (app->config_.vim_mode_enabled) gtk_widget_show(app->cmd_toggle_btn_);
            else { gtk_widget_hide(app->cmd_toggle_btn_); app->close_command_prompt(); }
            app->apply_beta_layout();
        }
        app->apply_theme_css();
        app->rebuild_user_scripts();
        app->sync_theme_to_webviews();
        app->sync_popup_setting_to_webviews();
        app->sync_media_settings_to_webviews();
        if (app->current_tab_ && app->current_tab_->uri.rfind("perow://settings", 0) == 0)
            app->load_uri_in_tab(app->current_tab_, "perow://settings/");
        app->show_status_toast("CONFIG IMPORTED & APPLIED LIVE!");
    } else if (msg == "split_toggle") {
        app->toggle_split_screen();
    } else if (msg.rfind("ext_install:", 0) == 0) {
        // ==================== EXTENSION INSTALL AND SAVE ====================
        HoreyeusExtension incoming = ExtensionsManager::parse_json_payload(msg.substr(12));
        // Advice only: what is accepted today is still accepted; the reason is shown so the author can fix the file.
        const std::string pext_why = validate_pext(incoming);
        if (!pext_why.empty()) app->show_status_toast("Extension: " + pext_why, 8000);
        if (!incoming.name.empty() || !incoming.id.empty()) app->prompt_install_extension(incoming);
    } else if (msg.rfind("ext_save:", 0) == 0) {
        HoreyeusExtension updated = ExtensionsManager::parse_json_payload(msg.substr(9));
        if (!updated.id.empty() || !updated.name.empty()) {
            HoreyeusExtension saved = app->extensions_.install_or_update(updated);
        if(saved.id.empty()){app->show_status_toast("Extension save failed");return;}
            app->rebuild_user_scripts();
            app->apply_extension_live_to_all_tabs(saved);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("perow://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("perow://extensions", 0) == 0))
                app->load_uri_in_tab(app->current_tab_, "perow://extensions/");
            app->show_status_toast("Saved " + saved.name + ".");
        }
    } else if (trusted && msg.rfind("reskins_install:", 0) == 0) {
        // ==================== RESKINS ====================
        std::vector<std::string> ids;
        if (!reskin::parse_ids_csv(msg.substr(16), ids)) { app->show_status_toast("Unknown reskin selection."); return; }
        const std::string before = app->config_.beta.preset;
        app->config_.beta.set_installed(ids);
        app->config_.beta.prompted = true;
        app->config_.save();
        if (app->config_.beta.preset != before) {
            app->switch_reskin("classic");  // the active reskin was removed: back to Original
        } else {
            for (const auto& t : app->tabs_) {
                if (t.get() != sender && t->web_view && t->uri.rfind("perow://settings", 0) == 0) webkit_web_view_reload(t->web_view);
            }
        }
        app->show_status_toast("RESKINS INSTALLED -> " + std::to_string(app->config_.beta.installed.size()) +
                               " (Original always included)", 3500);
    } else if (trusted && msg.rfind("reskin_switch:", 0) == 0) {
        app->switch_reskin(msg.substr(14));
    } else if (trusted && msg.rfind("reskin_vote:", 0) == 0) {
        app->send_reskin_vote(msg.substr(12));
    } else if (trusted && msg == "driftline_local_start" && source_uri.rfind("perow://home", 0) == 0) {
        // ==================== DRIFTLINE LOCAL SERVER ====================
        if (app->local_chatd_ && !app->local_chatd_->stopped && !app->local_chatd_->url.empty()) {
            app->copy_text_to_clipboard(app->local_chatd_->url);
            app->show_status_toast("Your server is running: " + app->local_chatd_->url + " (address copied)", 9000);
            app->open_tab(app->local_chatd_->url, true);
        } else if (!app->local_chatd_ || app->local_chatd_->stopped) {
            app->show_status_toast("Starting your Driftline server\u2026", 4000);
            app->local_chatd_ = local_chatd_start(UserConfig::data_root_dir(), [app](const std::string& url, const std::string& err) {
                if (!app_alive_flag() || !app_alive_flag()->load()) return;
                if (url.empty()) { app->show_status_toast("Driftline server: " + err, 8000); return; }
                app->copy_text_to_clipboard(url);
                app->show_status_toast("Your server is running: " + url + " (address copied, share it to invite people)", 12000);
                app->open_tab(url, true);
            });
        }
    } else if (trusted && msg == "driftline_local_stop" && source_uri.rfind("perow://home", 0) == 0) {
        local_chatd_stop(app->local_chatd_);
        app->local_chatd_.reset();
        app->show_status_toast("Your Driftline server is stopped.", 4000);
    } else if (trusted && msg == "reskins_done") {
        app->config_.beta.prompted = true;
        app->config_.save();
        if (sender->uri.rfind("perow://reskins", 0) == 0)
            app->load_uri_in_tab(sender, app->config_.homepage.empty() ? "perow://home/" : app->config_.homepage);
    } else if (trusted && beta::dev_enabled() &&
               (msg.rfind("cfg_beta_preset:", 0) == 0 || msg.rfind("cfg_beta:", 0) == 0)) {
        // ==================== DEVELOPER BETA LAYOUTS ====================
        bool changed = false;
        bool theme_changed = false;
        std::string note;
        if (msg.rfind("cfg_beta_preset:", 0) == 0) {
            const std::string id = msg.substr(16);
            if (const beta::Preset* p = beta::find_preset(id)) {
                const std::string code = app->config_.beta.apply_preset(id);
                if (!code.empty()) theme_changed = app->config_.import_shared_theme(code, true);
                changed = true;
                note = std::string("BETA LAYOUT -> ") + p->name;
            }
        } else {
            const std::string kv = msg.substr(9);
            const size_t eq = kv.find('=');
            if (eq != std::string::npos && app->config_.beta.set(kv.substr(0, eq), kv.substr(eq + 1))) {
                changed = true;
                note = "BETA OPTION -> " + kv.substr(0, eq) + " = " + kv.substr(eq + 1);
            }
        }
        if (!changed) { app->show_status_toast("Unknown beta layout option."); return; }
        app->config_.save();
        app->apply_theme_css();
        app->apply_beta_layout();
        app->update_tab_styles();
        if (theme_changed) app->rebuild_user_scripts();
        app->sync_theme_to_webviews();
        app->reload_beta_pages(theme_changed);
        if (theme_changed && app->privacy_panel_ && gtk_widget_is_visible(app->privacy_panel_)) app->render_privacy_panel();
        app->show_status_toast(note, 3500);
    } else if (trusted && msg.rfind("ext_action:", 0) == 0) {
        // ==================== EXTENSION ACTIONS, TOGGLE AND DELETE ====================
        app->run_extension_action(msg.substr(11));
    } else if (msg.rfind("ext_toggle:", 0) == 0) {
        std::string id = msg.substr(11);
        if (const HoreyeusExtension* ex = app->extensions_.find(id)) {
            if(!app->extensions_.set_enabled(id, !ex->enabled)){app->show_status_toast("Extension save failed");return;}
            app->rebuild_user_scripts();
            if (const HoreyeusExtension* up = app->extensions_.find(id)) app->apply_extension_live_to_all_tabs(*up);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("perow://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("perow://extensions", 0) == 0))
                app->load_uri_in_tab(app->current_tab_, "perow://extensions/");
        }
    } else if (msg.rfind("ext_delete:", 0) == 0) {
        std::string id = msg.substr(11);
        const HoreyeusExtension* old = app->extensions_.find(id);
        const std::string name = old && !old->name.empty() ? old->name : id;  // taken before it is gone
        if (app->extensions_.remove(id)) {
            app->rebuild_user_scripts();
            app->remove_extension_live_from_all_tabs(id);
            if (app->current_tab_ && (app->current_tab_->uri.rfind("perow://settings", 0) == 0 ||
                                      app->current_tab_->uri.rfind("perow://extensions", 0) == 0))
                app->load_uri_in_tab(app->current_tab_, "perow://extensions/");
            app->show_status_toast("Removed " + name + ".");
        }
    } else if (msg == "priv_isolate_toggle") {
        // ==================== PRIVACY BUTTONS, BOOKMARKS AND TRACKER REPORTS ====================
        app->toggle_tab_isolation_mode();
    } else if (msg == "priv_new_iso_tab") {
        app->open_tab("perow://home/", true, true, false);
        app->show_status_toast("OPENED NEW ISOLATED TAB [ISO]");
    } else if (msg == "priv_tor_browser_toggle") {
        app->toggle_tor_whole_browser();
    } else if (msg == "priv_new_tor_tab") {
        app->open_tab("perow://home/", true, true, true);
        app->show_status_toast("OPENED NEW TOR TAB [TOR]");
    } else if (msg == "priv_js_toggle") {
        app->toggle_js_blocker();
    } else if (msg.rfind("priv_scale:", 0) == 0) {
        try {
            double pct = std::stod(msg.substr(11));
            app->set_window_scale(pct / 100.0, true);
        } catch (...) {}
    } else if (trusted && msg.rfind("bookmark-keyword:", 0) == 0 && source_uri.rfind("perow://bookmarks", 0) == 0) {
        // [sugg] A97: the keyword field of a bookmark row ({"url":..,"keyword":..}); an empty keyword clears it.
        std::map<std::string, std::string> f;
        if (msg.size() > 6000 || !json_string_members(msg.substr(17), f) || !f.count("url")) return;
        const std::string url = f["url"];
        const std::string kw = f.count("keyword") ? f["keyword"] : std::string();
        if (kw.size() > 32 || kw.find_first_of(" \t\r\n\f\v") != std::string::npos) {
            app->show_status_toast("A keyword is up to " + std::to_string(BookmarkManager::kMaxKeywordChars) + " letters, digits or hyphens, without spaces.", 5000);
            return;
        }
        bool known = false;
        for (const auto& b : app->bookmarks_.page_bookmarks()) if (b.url == url) { known = true; break; }
        if (!known) return;
        if (app->bookmarks_.set_keyword(url, kw)) {
            app->show_status_toast(kw.empty() ? "Bookmark keyword removed." : "Bookmark keyword set. Type \"" + kw + "\" in the address bar.", 4000);
            app->bookmarks_changed();
            for (const auto& t : app->tabs_) if (t->web_view && t->uri.rfind("perow://bookmarks", 0) == 0) app->load_uri_in_tab(t.get(), "perow://bookmarks/");
        } else {
            app->show_status_toast("That keyword cannot be used: it needs 1-" + std::to_string(BookmarkManager::kMaxKeywordChars) +
                                   " letters, digits or hyphens, and another bookmark may already have it.", 6000);
        }
    } else if (trusted && msg.rfind("bookmarks-bulk:", 0) == 0 && source_uri.rfind("perow://bookmarks", 0) == 0) {
        // Many bookmarks or a whole folder at once (bookmarks_bulk.hpp): one message, one save, one reload.
        const auto request = bookmarks_bulk::parse(msg.substr(15));
        if (!request) return;
        const bookmarks_bulk::Outcome done = bookmarks_bulk::apply(app->bookmarks_, *request);
        for (const auto& url : done.removed) app->forget_bookmark_icon(url);
        app->bookmarks_changed();
        for (const auto& t : app->tabs_) if (t->web_view && t->uri.rfind("perow://bookmarks", 0) == 0) app->load_uri_in_tab(t.get(), "perow://bookmarks/");
        if (!done.message.empty()) app->show_status_toast(done.message, 4000);
    } else if (trusted && (msg.rfind("bookmark-edit:", 0) == 0 || msg.rfind("bookmark-move:", 0) == 0) &&
               source_uri.rfind("perow://bookmarks", 0) == 0) {
        std::map<std::string, std::string> f;
        if (msg.size() > 6000 || !json_string_members(msg.substr(14), f)) return;
        const bool moving = msg.rfind("bookmark-move:", 0) == 0;
        bool ok = false;
        if (moving) {
            std::string folder;
            if (!f.count("url") || !BookmarkManager::normalize_folder_name(f.count("folder") ? f["folder"] : std::string(), folder)) return;
            ok = app->bookmarks_.move_to_folder(f["url"], folder);
        } else {
            if (!f.count("old_url")) return;
            const std::string old_url = f["old_url"];
            std::string new_url = f.count("url") ? f["url"] : old_url;
            const std::string title = f.count("title") ? f["title"] : std::string();
            if (title.size() > 300) return;
            // A saved page stays a web or file address; only an unchanged address may keep any other scheme.
            const auto web = [](const std::string& u) {
                return u.size() < 4096 && (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0 || u.rfind("file://", 0) == 0);
            };
            if (new_url != old_url && !web(new_url)) { app->show_status_toast("A bookmark address must start with http://, https:// or file://", 5000); return; }
            ok = app->bookmarks_.update(old_url, title, new_url);
            if (ok && new_url != old_url) app->forget_bookmark_icon(old_url);
            if (!ok) app->show_status_toast("The bookmark could not be changed (address missing or already saved).", 5000);
        }
        if (ok) {
            app->bookmarks_changed();
            for (const auto& t : app->tabs_) if (t->web_view && t->uri.rfind("perow://bookmarks", 0) == 0) app->load_uri_in_tab(t.get(), "perow://bookmarks/");
        }
    } else if (msg == "bm_export") {
        app->export_bookmarks();
    } else if (msg.rfind("bm_del_page:", 0) == 0) {
        std::string url = msg.substr(12);
        app->bookmarks_.remove_page(url);
        app->forget_bookmark_icon(url);
        app->bookmarks_changed();
        if (app->current_tab_ && app->current_tab_->uri.rfind("perow://bookmarks", 0) == 0) {
            app->load_uri_in_tab(app->current_tab_, "perow://bookmarks/");
        }
        app->show_status_toast_action("DELETED BOOKMARK: " + url, "Undo", [app]() { app->undo_bookmark_removal(); });  // [data] B94
    } else if (trusted && msg.rfind("reading_", 0) == 0 && source_uri.rfind("perow://reading", 0) == 0) {
        // Reading-list buttons: only the internal page, through the privileged bridge, may change the list.
        const size_t colon = msg.find(':');
        const std::string verb = colon == std::string::npos ? msg : msg.substr(0, colon + 1);  // [fix3] 7: with the colon, as on the page_messages whitelist
        const std::string url = colon == std::string::npos ? std::string() : msg.substr(colon + 1);
        bool changed = false;
        if (url.size() > ReadingList::kMaxUrl) return;
        if (verb == "reading_toggle:") changed = app->reading_.toggle_read(url);
        else if (verb == "reading_remove:") {
            std::string offline;
            changed = app->reading_.remove(url, offline);
            delete_offline_copy((fs::path(app->bookmarks_.storage_dir()) / "reading_offline").string(), offline);
        }
        else if (verb == "reading_open:") app->reading_.set_read(url, true);  // the link itself navigates; no reload
        if (changed && sender->uri.rfind("perow://reading", 0) == 0) app->load_uri_in_tab(sender, "perow://reading/");
    } else if (trusted && msg.rfind("reading-open-offline:", 0) == 0 && source_uri.rfind("perow://reading", 0) == 0) {
        // [save] reading-open-offline: open the offline copy of a reading-list item. The path comes only from the list
        // (offline_path_of(url)), never from the message, and must be a regular .mhtml file directly inside reading_offline.
        std::map<std::string, std::string> f;
        if (msg.size() > 4200 || !json_string_members(msg.substr(21), f) || !f.count("url")) return;
        const std::string& url = f["url"];
        if (url.empty() || url.size() > ReadingList::kMaxUrl) return;
        const std::string stored = app->reading_.offline_path_of(url);
        if (stored.empty()) { app->show_status_toast("No offline copy of this page.", 4000); return; }
        std::error_code ec;
        const fs::path dir = fs::weakly_canonical(fs::path(app->bookmarks_.storage_dir()) / "reading_offline", ec);
        const fs::path file = ec ? fs::path() : fs::canonical(fs::path(stored), ec);
        if (ec || file.empty() || dir.empty() || file.parent_path() != dir || file.extension() != ".mhtml" || !fs::is_regular_file(file, ec) || ec) {
            app->show_status_toast("The offline copy is missing.", 4000);
            return;
        }
        app->open_tab(path_to_file_uri(file), true);
    } else if (msg.rfind("resources:", 0) == 0) {
        const std::vector<std::string> hosts = port::parse_resource_hosts(msg);
        if (!hosts.empty()) {
            app->privacy_.observe_third_party_hosts(hosts);
            // [data] A48: per-tracker counts for the privacy report (memory only). Counted only while something that blocks is on
            // (a loaded filter list or strict tracker blocking), and never for isolated or Tor tabs.
            if (sender && !sender->isolated && !sender->tor_enabled && !app->config_.tor_whole_browser &&
                (g_filter || app->config_.strict_tracker_block_on_start))
                for (const auto& h : hosts) if (PrivacyManager::is_tracker_domain(h)) app->privacy_.note_blocked(h);
            app->update_privacy_badge();
        }
    }
}

// ==================== PAGE LOAD AND NAVIGATION CALLBACKS ====================
void BrowserApp::on_load_changed(WebKitWebView* view, WebKitLoadEvent ev, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    BrowserTab* tab = nullptr;
    for (const auto& t : app->tabs_) if (t->web_view == view) { tab = t.get(); break; }
    if (!tab) return;

    const gchar* cur_uri = webkit_web_view_get_uri(view);
    // Failed load -> built-in error page (marked 1 by on_load_failed): its commit makes the address bar badge
    // "Not secure" (2); the commit of any other page clears the mark.
    if (ev == WEBKIT_LOAD_COMMITTED) {
        const intptr_t mark = reinterpret_cast<intptr_t>(g_object_get_data(view, "pw-error-page"));
        g_object_set_data(view, "pw-error-page", reinterpret_cast<gpointer>(static_cast<intptr_t>(mark == 1 ? 2 : 0)));
        // A page that really loaded ends the "browser chose https" offer: a later failure is a plain error.
        if (mark != 1) if (auto* chosen = static_cast<std::string*>(g_object_get_data(view, "pw-https-chosen"))) chosen->clear();
    }
    // A page on a host with a remembered zoom opens at it; any other page opens at the default zoom.
    if (ev == WEBKIT_LOAD_COMMITTED && cur_uri && !tab->isolated && !tab->tor_enabled && !app->config_.tor_whole_browser &&
        (std::strncmp(cur_uri, "http://", 7) == 0 || std::strncmp(cur_uri, "https://", 8) == 0)) {
        const std::optional<double> z = g_site_prefs.zoom(SitePrefs::host_of(cur_uri));
        const double want = z ? std::clamp(*z, 0.5, 2.5) : std::clamp(app->config_.default_zoom, 0.5, 2.5);
        if (std::fabs(want - tab->zoom_level) > 1e-6) {
            tab->zoom_level = want;
            webkit_web_view_set_zoom_level(view, std::clamp(want * app->config_.ui_scale, 0.5, 3.0));
            if (tab == app->current_tab_) keys_zoom_chip_set(want, app->config_.default_zoom);  // [keys] B60
        }
    }
    // The page the view committed to: its own site settings, and nothing may still wait for an answer of the old page.
    if (ev == WEBKIT_LOAD_COMMITTED) {
        tab->reader_mode = false;  // a new document never has the simple reader
        perm_drop_view(view);
        if (cur_uri && !tab->udp)
            apply_site_view_settings(view, cur_uri, tab->isolated, tab->tor_enabled || app->config_.tor_whole_browser,
                                     app->build_user_agent(), app->config_.allow_popups);
    }
    // Back or forward to another page ends the goudp:// helper.
    if (ev == WEBKIT_LOAD_COMMITTED && tab->udp && cur_uri && !is_goudp_url(cur_uri)) {
        go_udp_stop(tab->udp, tab->tor_enabled || app->config_.tor_whole_browser);
        tab->udp.reset();
        webkit_user_content_manager_unregister_script_message_handler(tab->content_manager, "horeyeusgoudp");
        set_link_hints(view, true);
        set_media_stream(view, false);
        app->rebuild_user_scripts();
    }
    // Passkeys: track the committed origin + navigation generation; any navigation start, redirect or
    // commit closes an open passkey prompt of this view (its result is never delivered afterwards).
    if (app->passkeys_) app->passkeys_->on_load_event(view, ev);
    if (ev == WEBKIT_LOAD_COMMITTED && app->is_auto_media_fullscreen_ && view == app->fullscreen_view_) {
        app->leave_media_fullscreen(false);
    }
    // perow://act/ carries action data (including vault passwords): never record or display it.
    if (cur_uri && std::string(cur_uri).rfind("perow://act", 0) == 0) return;
    if (cur_uri && *cur_uri && std::string(cur_uri) != "about:blank") {
        tab->uri = cur_uri;
        if (tab == app->current_tab_ && is_web_uri(tab->uri)) app->last_web_tab_ = tab;
        app->apply_js_policy_for_tab(tab);
        if (ev == WEBKIT_LOAD_COMMITTED) {
            // WebKit still reports the previous page's icon here: drop it when the site changed.
            if (PrivacyManager::extract_site_host(tab->uri) != tab->icon_host) app->update_tab_icon(tab, true);
            if (!app->config_.tor_whole_browser && !tab->isolated && !tab->tor_enabled) {
                // [fix3] 5b: an offline reading copy opened from the reading list (file:// inside reading_offline) is no visit.
                bool offline_copy = false;
                if (tab->uri.rfind("file://", 0) == 0) {
                    const fs::path off = fs::path(app->bookmarks_.storage_dir()) / "reading_offline";
                    std::error_code oec;
                    offline_copy = fix3::is_offline_copy_uri(tab->uri, off.string()) ||
                                   fix3::is_offline_copy_uri(tab->uri, fs::weakly_canonical(off, oec).string());
                }
                if (should_record_history(tab->uri, false) && !offline_copy) app->privacy_.record_history(tab->uri);
                engagement_note_page(app->config_, tab->uri);
            }
            if (app->privacy_.is_site_saved(tab->uri)) {
                std::string restore_js = app->privacy_.build_site_storage_restore_script(tab->uri);
                if (!restore_js.empty()) {
                    webkit_web_view_evaluate_javascript(view, restore_js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                }
            }
            app->sync_account_to_project_origins(view);
        }
        // Two sites that share one icon address give no notify::favicon, so look again at the end.
        if (ev == WEBKIT_LOAD_FINISHED) app->update_tab_icon(tab);
        if (ev == WEBKIT_LOAD_FINISHED && !tab->udp && !tab->isolated && !tab->tor_enabled && !tab->own_wdm && app->wdm_ && is_web_uri(tab->uri))
            gtk_kept::page_loaded(webkit_website_data_manager_get_cookie_manager(app->wdm_), app->config_, app->privacy_.saved_dir(), tab->uri);
        // Stored per-site choices (never for isolated or Tor tabs): elements the user hid, and the reader as the site's default.
        if (!tab->udp && !tab->isolated && !tab->tor_enabled && !app->config_.tor_whole_browser && is_web_uri(tab->uri)) {
            const std::string site = SitePrefs::host_of(tab->uri);
            if (ev == WEBKIT_LOAD_COMMITTED && !site.empty()) {
                const std::string css = element_hide_css(g_site_prefs.hidden_selectors(site));
                if (!css.empty()) {
                    const std::string js = site_css_js(css);
                    webkit_web_view_evaluate_javascript(view, js.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                }
            }
            if (ev == WEBKIT_LOAD_FINISHED && !site.empty() && tab == app->current_tab_ && !tab->reader_mode &&
                g_site_prefs.reader_default(site)) {
                g_reader_auto = true;
                app->toggle_reader_mode();
                g_reader_auto = false;
            }
        }
        // Web pages only (never perow://, goudp://, go://): forced dark mode, and the scroll position after back/forward.
        if (ev == WEBKIT_LOAD_FINISHED && !tab->udp && is_web_uri(tab->uri)) {
            g_force_dark_on = app->config_.force_dark_web;
            if (g_force_dark_on) force_dark_apply_to_view(view);
            TabExtra& ex = tab_extra(view);
            if (ex.back_forward) {
                ex.back_forward = false;
                const auto hit = ex.scroll.find(tab->uri);
                if (hit != ex.scroll.end() && hit->second > 0) {
                    const std::string rjs = scroll_restore_js(hit->second);
                    webkit_web_view_evaluate_javascript(view, rjs.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
                }
            }
        }
    }
    if (tab == app->current_tab_) {
        if (ev == WEBKIT_LOAD_STARTED) {
            app->page_is_loading_ = true;
            gtk_widget_show(app->load_bar_);
            gtk_progress_bar_set_fraction(reinterpret_cast<GtkProgressBar*>(app->load_bar_), 0.15);
        } else if (ev == WEBKIT_LOAD_FINISHED) {
            app->page_is_loading_ = false;
            gtk_widget_hide(app->load_bar_);
            app->update_privacy_badge();
            app->sync_account_to_project_origins(view);
        }
        if (!gtk_widget_has_focus(app->url_entry_)) {
            gtk_entry_set_text(reinterpret_cast<GtkEntry*>(app->url_entry_), tab->uri.c_str());
        }
        app->update_nav_buttons();
        app->update_security_badge();
        app->update_bookmark_button();
        if (app->config_.bookmarks_bar_mode_effective() == "new_tab_only") app->apply_bookmarks_bar();  // navigation off/onto the start page
    }
}

void BrowserApp::on_title_notify(GObject* obj, void*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    auto* view = reinterpret_cast<WebKitWebView*>(obj);
    const gchar* title = webkit_web_view_get_title(view);
    if (!title || !*title) return;
    for (const auto& t : app->tabs_) {
        if (t->web_view == view) {
            t->title = title;
            // [fix4] 3: same conditions as privacy_.record_history on load commit: normal tabs, web pages only; memory only.
            if (!t->udp && !t->isolated && !t->tor_enabled && !app->config_.tor_whole_browser && should_record_history(t->uri, false))
                g_history_titles.set(t->uri, t->title);
            app->update_tab_label(t.get());
            if (t.get() == app->current_tab_) {
                gtk_window_set_title(reinterpret_cast<GtkWindow*>(app->window_),
                                     (t->title + " \xE2\x80\x94 PEROW").c_str());
            }
            if (t.get() == app->split_tab_ && app->split_title_lbl_) {
                gtk_label_set_text(reinterpret_cast<GtkLabel*>(app->split_title_lbl_), ("SPLIT: " + t->title).c_str());
            }
            break;
        }
    }
}

void BrowserApp::on_progress_notify(GObject* obj, void*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    auto* view = reinterpret_cast<WebKitWebView*>(obj);
    if (!app->current_tab_ || app->current_tab_->web_view != view) return;
    double p = webkit_web_view_get_estimated_load_progress(view);
    if (p > 0.0 && p < 1.0) {
        gtk_widget_show(app->load_bar_);
        gtk_progress_bar_set_fraction(reinterpret_cast<GtkProgressBar*>(app->load_bar_), p);
    } else {
        gtk_widget_hide(app->load_bar_);
    }
}

gboolean BrowserApp::on_decide_policy(WebKitWebView* view,
                                      WebKitPolicyDecision* decision,
                                      WebKitPolicyDecisionType type,
                                      gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        auto* resp = reinterpret_cast<WebKitResponsePolicyDecision*>(decision);
        if (!webkit_response_policy_decision_is_mime_type_supported(resp)) {
            webkit_policy_decision_download(decision);
            return 1;
        }
        return 0;
    }
    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION &&
        type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) return 0;
    auto* nav = reinterpret_cast<WebKitNavigationPolicyDecision*>(decision);
    WebKitNavigationAction* action = webkit_navigation_policy_decision_get_navigation_action(nav);
    if (!action) return 0;
    WebKitURIRequest* req = webkit_navigation_action_get_request(action);
    if (!req) return 0;
    const gchar* uri_c = webkit_uri_request_get_uri(req);
    if (!uri_c) return 0;
    std::string uri = uri_c;
    const bool browser_step = app->go_step_view_ == view;
    if (browser_step) app->go_step_view_ = nullptr;
    // Remember that this navigation is a back/forward step: the page opens at the scroll position it was left at.
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION)
        tab_extra(view).back_forward = webkit_navigation_action_get_navigation_type(action) == WEBKIT_NAVIGATION_TYPE_BACK_FORWARD;
    // Per-site settings (user agent, pop-ups, autoplay, camera) for the site this navigation goes to. Script-started
    // loads without a user gesture are skipped: they are mostly frames and ads, which must not change the page's settings.
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && is_web_uri(uri) &&
        (webkit_navigation_action_get_navigation_type(action) != WEBKIT_NAVIGATION_TYPE_OTHER ||
         webkit_navigation_action_is_user_gesture(action))) {
        for (const auto& t : app->tabs_)
            if (t->web_view == view) {
                apply_site_view_settings(view, uri, t->isolated, t->tor_enabled || app->config_.tor_whole_browser,
                                         app->build_user_agent(), app->config_.allow_popups);
                break;
            }
    }

    // A goudp:// app has no network: it may not navigate or open windows. Only the browser moves the tab.
    for (const auto& t : app->tabs_) {
        if (t->web_view != view || !t->udp) continue;
        if (!browser_step) {
            webkit_policy_decision_ignore(decision);
            return 1;
        }
        if (!is_goudp_url(uri)) {  // back or forward out of the app: its scripts come back before the page does
            go_udp_stop(t->udp, t->tor_enabled || app->config_.tor_whole_browser);
            t->udp.reset();
            webkit_user_content_manager_unregister_script_message_handler(t->content_manager, "horeyeusgoudp");
            set_link_hints(view, true);
            set_media_stream(view, false);
        set_media_stream(view, false);
            app->rebuild_user_scripts();
        }
    }

    // A link or script that still uses an older internal scheme: loaded again as perow://. Only a click counts.
    if (has_legacy_scheme(uri)) {
        webkit_policy_decision_ignore(decision);
        if (!webkit_navigation_action_is_user_gesture(action)) return 1;
        for (const auto& t : app->tabs_) {
            if (t->web_view != view) continue;
            const std::string to = migrate_legacy_scheme(uri);
            if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) app->open_tab(to, true, t->isolated, t->tor_enabled);
            else app->load_uri_in_tab(t.get(), to);
            break;
        }
        return 1;
    }
    if (uri == "about:home" || uri == "about:bookmarks") {
        webkit_policy_decision_ignore(decision);
        for (const auto& t : app->tabs_) if (t->web_view == view) { app->load_uri_in_tab(t.get(), uri); return 1; }
        return 1;
    }
    // Email, phone and program links (external_links.hpp): WebKit cannot show them, and only a click may use one.
    if (external_links::kind_of(uri) != external_links::Kind::NotExternal) {
        webkit_policy_decision_ignore(decision);
        if (!webkit_navigation_action_is_user_gesture(action)) return 1;
        for (const auto& t : app->tabs_) {
            if (t->web_view != view) continue;
            const ui_life::TabMode m = ui_life::inherited_tab_mode(t->isolated, t->tor_enabled, app->config_.tor_whole_browser);
            const external_links::Step step = external_links::plan(uri, app->config_.email_links, app->config_.email_links_url,
                                                                   t->tor_enabled || app->config_.tor_whole_browser);
            if (step.what == external_links::Step::WebMail) app->open_tab(step.url, true, m.isolated, m.tor);
            else if (step.what == external_links::Step::Ask)
                app->show_status_toast_action(step.text, "Open", [url = step.url]() {
                    if (external_links::safe_for_launch(url)) open_path_detached(url);
                }, 12000);
            else app->show_status_toast(step.text, 6000);
            break;
        }
        return 1;
    }
    if (is_go_url(uri) || is_goudp_url(uri)) {
        // Only a click or similar may open a go:// page: an iframe or script must not take over the tab.
        // The browser's own back/forward/reload carry no page gesture but were asked for by the user.
        const WebKitNavigationType kind = webkit_navigation_action_get_navigation_type(action);
        const bool history_step = browser_step && (kind == WEBKIT_NAVIGATION_TYPE_BACK_FORWARD ||
                                                   kind == WEBKIT_NAVIGATION_TYPE_RELOAD);
        if (history_step) {
            // WebKit cannot fetch go://, so this fails and on_load_failed supplies the shell. Loading it
            // from there keeps the back/forward list as it is.
            app->go_step_load_ = view;
            webkit_policy_decision_use(decision);
            return 1;
        }
        webkit_policy_decision_ignore(decision);
        if (!webkit_navigation_action_is_user_gesture(action)) return 1;
        for (const auto& t : app->tabs_) {
            if (t->web_view != view) continue;
            if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) app->open_tab(uri, true, t->isolated, t->tor_enabled);
            else app->load_uri_in_tab(t.get(), uri);
            break;
        }
        return 1;
    }
    // [life] A43: Ctrl+click and middle-click on a link open a background tab (Shift: in front), next to the current tab, with the
    // privacy mode of the tab the click was in (isolation and Tor are inherited, never dropped). Only a real user click counts.
    {
        const ui_life::LinkOpen lo = ui_life::link_open_mode(
            webkit_navigation_action_get_navigation_type(action) == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED,
            webkit_navigation_action_is_user_gesture(action) != 0, webkit_navigation_action_get_mouse_button(action),
            webkit_navigation_action_get_modifiers(action));
        if (lo != ui_life::LinkOpen::Normal && is_web_uri(uri)) {
            for (const auto& t : app->tabs_) {
                if (t->web_view != view) continue;
                if (t->udp) break;
                const ui_life::TabMode m = ui_life::inherited_tab_mode(t->isolated, t->tor_enabled, app->config_.tor_whole_browser);
                webkit_policy_decision_ignore(decision);
                app->open_link_tab(t.get(), uri, lo == ui_life::LinkOpen::Foreground, m.isolated, m.tor);
                return 1;
            }
        }
    }
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        if (app->config_.allow_popups) {
            webkit_policy_decision_use(decision);
            return 1;
        }
        webkit_policy_decision_ignore(decision);
        bool inherit_tor = false, inherit_iso = false;
        BrowserTab* src = nullptr;
        for (const auto& t : app->tabs_) {
            if (t->web_view == view) { src = t.get(); inherit_tor = t->tor_enabled; inherit_iso = t->isolated; break; }
        }
        app->open_link_tab(src, uri, true, inherit_iso, inherit_tor);
        return 1;
    }
    return 0;
}

gboolean BrowserApp::on_enter_fullscreen(WebKitWebView* view, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    app->enter_media_fullscreen(view, false);
    return 0;
}

gboolean BrowserApp::on_leave_fullscreen(WebKitWebView*, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    app->leave_media_fullscreen(false);
    return 0;
}

gboolean BrowserApp::on_load_failed(WebKitWebView* view, WebKitLoadEvent,
                                    const gchar* failing_uri, GError* error, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    std::string uri = failing_uri ? failing_uri : "";
    std::string msg = (error && error->message) ? error->message : "Load failed";
    if (msg.find("Load request cancelled") != std::string::npos) return 0;
    // [save] download defects: a navigation that turned into a download is reported as a failed load: no error page, no error mark.
    if (error && is_download_handoff_failure(g_quark_to_string(error->domain), error->code)) {
        debuglog::log("load", "load handed over to a download, code " + std::to_string(error->code));
        return 1;
    }
    if (error) debuglog::log("load", "load failed, code " + std::to_string(error->code));
    // An action that reloads its page interrupts the perow://act/ load. Its URL carries the action
    // data (including vault passwords), so it must never be shown on an error page.
    if (uri.rfind("perow://act", 0) == 0) return 1;

    if (app->go_step_load_ == view && (is_go_url(uri) || is_goudp_url(uri))) {
        app->go_step_load_ = nullptr;
        for (const auto& t : app->tabs_) if (t->web_view == view) { app->load_uri_in_tab(t.get(), uri); break; }
        return 1;
    }

    for(auto& tab:app->tabs_) if(tab->web_view==view && (tab->tor_enabled || app->config_.tor_whole_browser) && uri.rfind("perow://",0)!=0) {
        tab->pending_tor_url=uri;app->load_uri_in_tab(tab.get(),"perow://tor-blocked/");return 1;
    }
    {
        // B53/B76: the browser itself chose https for a typed address and the connection was refused or timed out.
        auto* chosen = static_cast<std::string*>(g_object_get_data(view, "pw-https-chosen"));
        if (chosen && !chosen->empty() && *chosen == uri) {
            chosen->clear();  // at most once per navigation
            const auto fb = http_fallback_for(uri, error ? g_quark_to_string(error->domain) : "", error ? error->code : 0, false, msg);
            if (fb && fb->rfind("http://", 0) == 0) {
                g_object_set_data(view, "pw-error-page", reinterpret_cast<gpointer>(static_cast<intptr_t>(1)));
                webkit_web_view_load_html(view, build_http_fallback_page_html(app->config_, uri, *fb).c_str(), uri.c_str());
                app->show_status_toast("The secure connection to this site failed.", 5000);
                return 1;
            }
        }
    }
    // [sugg] B86: when the failed address is what the user just typed, the page offers to search for that text instead.
    const std::string typed_for_err = sugg_typed_for_error(uri, g_sugg.last_url, g_sugg.last_raw, static_cast<long long>(std::time(nullptr)), g_sugg.last_at);
    const std::string reason = load_error_reason(error ? g_quark_to_string(error->domain) : "", error ? error->code : 0, msg);
    const std::string html = typed_for_err.empty()
        ? build_load_error_page_html(app->config_, uri, reason)
        : build_load_error_page_html(app->config_, uri, reason, typed_for_err, settings_engine_name(app->config_),
                                     app->config_.search_url_for(url_encode(typed_for_err)));
    g_object_set_data(view, "pw-error-page", reinterpret_cast<gpointer>(static_cast<intptr_t>(1)));  // 2 once the error page commits
    webkit_web_view_load_html(view, html.c_str(), uri.c_str());
    app->show_status_toast("Page did not load: " + msg);
    return 1;
}

// ==================== PEROW:// PAGE SCHEME ====================
void BrowserApp::on_horeyeus_scheme(WebKitURISchemeRequest* request, gpointer data) {
    auto* app = static_cast<BrowserApp*>(data);
    const gchar* raw_uri = webkit_uri_scheme_request_get_uri(request);
    std::string uri = raw_uri ? raw_uri : "perow://home/";
    size_t q = uri.find_first_of("?#");
    std::string clean = (q == std::string::npos) ? uri : uri.substr(0, q);
    std::string rest = (clean.rfind("perow://", 0) == 0) ? clean.substr(8) : clean;
    size_t slash = rest.find('/');
    std::string host = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    if (host == "settings") {
        const std::string pick = ui_i18n::lang_from_uri(uri);
        if (!pick.empty() && pick != app->config_.ui_language) { app->config_.ui_language = pick; app->config_.save(); }
        const std::string corner = corners::style_from_uri(uri);
        if (!corner.empty() && corner != app->config_.corner_style) {
            app->config_.corner_style = corner;
            app->config_.save();
            app->apply_theme_css();
        }
    }
    const bool lang_picker = (host == "settings" || host == "extensions");
    auto html_mime = "text/html; charset=utf-8";
    auto send_html = [&](const std::string& html) {
        finish_scheme_with_string(request,
            finish_builtin_page(html, app->config_, lang_picker) +
                // The AI page polls and streams, so it keeps the real message bridge: rerouting each post() through a
                // perow://act/ navigation would reload it every second.
                // Settings keeps the real bridge for its cfg_* messages (page_actions::settings_direct_messages): a plain switch
                // saves without the whole page reloading and jumping back to the first section.
                (host == "ai" ? std::string()
                              : page_actions::route_script(app->config_.bridge_token,
                                    lang_picker ? page_actions::settings_direct_messages() : std::vector<std::string>())),
            html_mime);
    };

    const std::string path = (slash == std::string::npos) ? "/" : rest.substr(slash);
    if (path.rfind("/__api/", 0) == 0) {
        // Built-in market/forum data: the browser makes the request natively (community_api.hpp).
        const port::ApiCall call = port::parse_api_call(uri, app->config_.bridge_token);
        if (!call.ok) {
            finish_scheme_with_string(request, community::error_json("Not allowed."), "application/json; charset=utf-8");
            return;
        }
        const std::string origin = app->account_.api_origin, token = app->account_.token, theme = app->config_.theme_name();
        const std::string proxy = app->config_.tor_whole_browser ? app->active_tor_proxy_uri_ : std::string();
        const std::string root = UserConfig::data_root_dir();
        g_object_ref(request);
        std::thread([request, call, origin, token, theme, proxy, root]() {
            struct Done { WebKitURISchemeRequest* req; std::string body; };
            auto* done = new Done{request, port::run_api_call(call, origin, token, theme, proxy, root)};
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<Done> dn(static_cast<Done*>(d));
                finish_scheme_with_string(dn->req, dn->body, "application/json; charset=utf-8");
                g_object_unref(dn->req);
                return 0;
            }, done);
        }).detach();
        return;
    }
    if (host == "cookies") {
        // The cookie list comes from the cookie manager of the shared profile, so the answer is sent when it arrives.
        WebKitCookieManager* cm = app->wdm_ ? webkit_website_data_manager_get_cookie_manager(app->wdm_) : nullptr;
        if (!cm) { send_html(cookies_html("[]", &app->config_)); return; }
        struct Ctx { WebKitURISchemeRequest* req; BrowserApp* app; WebKitCookieManager* cm; std::shared_ptr<std::atomic<bool>> alive; };
        g_object_ref(request);
        webkit_cookie_manager_get_all_cookies(cm, nullptr, +[](GObject*, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> c(static_cast<Ctx*>(d));
            GError* err = nullptr;
            GList* list = webkit_cookie_manager_get_all_cookies_finish(c->cm, res, &err);
            if (err) g_error_free(err);
            std::vector<CookieRow> rows;
            for (GList* l = list; l; l = l->next) {
                auto* ck = static_cast<SoupCookie*>(l->data);
                CookieRow r;
                r.domain = soup_cookie_get_domain(ck) ? soup_cookie_get_domain(ck) : "";
                r.name = soup_cookie_get_name(ck) ? soup_cookie_get_name(ck) : "";
                r.path = soup_cookie_get_path(ck) ? soup_cookie_get_path(ck) : "/";
                r.secure = soup_cookie_get_secure(ck) != 0;
                r.http_only = soup_cookie_get_http_only(ck) != 0;
                if (GDateTime* ex = soup_cookie_get_expires(ck)) r.expires = g_date_time_to_unix(ex);
                if (rows.size() < 20000) rows.push_back(std::move(r));
                soup_cookie_free(ck);  // values are never read or kept
            }
            g_list_free(list);
            if (c->alive && c->alive->load()) {
                // lang_picker is false for this page; the bridge script is the same one send_html adds.
                finish_scheme_with_string(c->req,
                    finish_builtin_page(cookies_html(cookies_to_json(rows), &c->app->config_), c->app->config_, false) +
                        page_actions::route_script(c->app->config_.bridge_token),
                    "text/html; charset=utf-8");
            }
            g_object_unref(c->req);
        }, new Ctx{request, app, cm, app_alive_flag()});
        return;
    }
    if (host == "privacy-report") {
        // [data] A48/A61: tracker counts (memory only, this session) and the cookie totals of the shared profile.
        const std::vector<std::pair<std::string, int>> all_blocked = app->privacy_.top_blocked(100000);
        size_t blocked_total = 0;
        for (const auto& b : all_blocked) blocked_total += static_cast<size_t>(b.second);
        std::vector<std::pair<std::string, int>> top(all_blocked.begin(), all_blocked.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(all_blocked.size(), 10)));
        WebKitCookieManager* cm = app->wdm_ ? webkit_website_data_manager_get_cookie_manager(app->wdm_) : nullptr;
        if (!cm) { send_html(privacy_report_html(ui_data::privacy_report_json(top, 0, 0, blocked_total, !g_filter), &app->config_)); return; }
        struct Ctx { WebKitURISchemeRequest* req; BrowserApp* app; WebKitCookieManager* cm; std::vector<std::pair<std::string, int>> top; size_t blocked_total; std::shared_ptr<std::atomic<bool>> alive; };
        g_object_ref(request);
        webkit_cookie_manager_get_all_cookies(cm, nullptr, +[](GObject*, GAsyncResult* res, gpointer d) {
            std::unique_ptr<Ctx> c(static_cast<Ctx*>(d));
            GError* err = nullptr;
            GList* list = webkit_cookie_manager_get_all_cookies_finish(c->cm, res, &err);
            if (err) g_error_free(err);
            std::vector<CookieRow> rows;  // only the domain is read: no names, no values
            for (GList* l = list; l; l = l->next) {
                auto* ck = static_cast<SoupCookie*>(l->data);
                CookieRow r;
                r.domain = soup_cookie_get_domain(ck) ? soup_cookie_get_domain(ck) : "";
                if (rows.size() < 20000) rows.push_back(std::move(r));
                soup_cookie_free(ck);
            }
            g_list_free(list);
            if (c->alive && c->alive->load()) {
                const int sites = static_cast<int>(group_cookies_by_site(rows).size());
                finish_scheme_with_string(c->req,
                    finish_builtin_page(privacy_report_html(ui_data::privacy_report_json(c->top, sites, static_cast<int>(rows.size()), c->blocked_total, !g_filter), &c->app->config_),
                                        c->app->config_, false) + page_actions::route_script(c->app->config_.bridge_token),
                    "text/html; charset=utf-8");
            }
            g_object_unref(c->req);
        }, new Ctx{request, app, cm, std::move(top), blocked_total, app_alive_flag()});
        return;
    }
    if (host == "sessions") {
        send_html(sessions_html(list_sessions(sessions_dir()), &app->config_));
        return;
    }
    if (host == "tabs") {
        const BrowserTab* self = nullptr;
        WebKitWebView* view = webkit_uri_scheme_request_get_web_view(request);
        for (const auto& t : app->tabs_) if (t->web_view == view) { self = t.get(); break; }
        send_html(tabs_page::tabs_page_html(tabs_page_rows(app->tabs_, app->current_tab_, self, app->config_.tor_whole_browser), &app->config_));
        return;
    }
    if (host == "shortcuts") {
        // The list comes from the keymap as it is now, so a rebound key shows up here.
        auto q = [](const std::string& v) {
            std::string o = "\"";
            for (const char ch : v) {
                if (ch == '"' || ch == '\\') { o += '\\'; o += ch; }
                else if (static_cast<unsigned char>(ch) < 0x20) o += ' ';
                else o += ch;
            }
            return o + "\"";
        };
        std::string rows = "[";
        bool first = true;
        for (const auto& a : keybinds::actions()) {
            if (!first) rows += ",";
            first = false;
            rows += "{\"action\":" + q(a.label) + ",\"keys\":[";
            bool fk = true;
            for (const auto& c : app->keymap_.combos(a.id)) {
                if (!fk) rows += ",";
                fk = false;
                rows += q(keybinds::display(c));
            }
            rows += "]}";
        }
        rows += "]";
        send_html(shortcuts_help_html(rows, &app->config_));
        return;
    }
    if (host == "source") {
        send_html(source_view_html(g_source_url, g_source_text, &app->config_));
        return;
    }
    if (host == "qr") {  // [keys] A95: the address is the last "QR code" share choice, kept in memory only
        namespace d = tools_pages_detail;
        const std::string svg = qr_svg(g_qr_url);
        const std::string body = svg.empty()
            ? "<section class=\"card\"><p>" + std::string(g_qr_url.empty() ? "There is no address to show." : "This address is too long for a QR code (up to 213 bytes).") + "</p></section>"
            : "<section class=\"card\">" + svg + "<p class=\"muted\">" + d::esc(g_qr_url) + "</p></section>";
        send_html(d::page("QR code", "Scan it with a phone", "", body, "", "QR code", &app->config_));
        return;
    }
    if (host == "page-info") {
        PageInfoData d;
        d.url = g_page_info_target;
        d.host = SitePrefs::host_of(d.url);
        d.certificate = g_page_info_certificate;
        d.kind = page_facts::kind_of(d.url, g_page_info_failed, d.certificate);
        d.is_tor = g_page_info_tor || app->config_.tor_whole_browser;
        d.is_private = g_page_info_private || d.is_tor;
        d.cookie_count = g_page_info_cookies;
        d.tracker_count = static_cast<int>(app->privacy_.stats().observed_trackers);
        if (!d.host.empty() && !d.is_private) {
            if (!g_site_prefs_path.empty()) g_site_prefs.refresh(g_site_prefs_path);  // choices made in other windows
            static const char* const kKinds[] = {"camera", "microphone", "location", "notifications", "popups", "autoplay"};
            d.perms_json = "{";
            for (size_t i = 0; i < 6; ++i) {
                const Perm p = g_site_prefs.permission(d.host, kKinds[i]);
                d.perms_json += std::string(i ? "," : "") + "\"" + kKinds[i] + "\":\"" + (p == Perm::Allow ? "allow" : p == Perm::Block ? "block" : i == 5 ? "allow" : "ask") + "\"";  // [gaps] A86: autoplay is allowed unless blocked
            }
            d.perms_json += "}";
            if (const std::optional<double> z = g_site_prefs.zoom(d.host)) d.zoom = site_cards::zoom_percent(*z);
            d.reader = g_site_prefs.reader_default(d.host);
            for (const char* kind : permission_defaults::kKinds)
                if (permission_defaults::blocked(app->config_.permission_defaults, kind)) d.refused.push_back(kind);
        }
        send_html(page_info_html(d, &app->config_));
        return;
    }
    if (host == "site-settings") {
        std::vector<std::array<std::string, 3>> presets;
        for (const auto& u : ua_presets()) presets.push_back({u.id, u.label, u.ua});
        send_html(ui_gaps::autoplay_without_ask(site_settings_html(g_site_prefs.to_json(), presets, &app->config_)));  // [gaps] A86: no dead "Ask" for autoplay
        return;
    }
    if (host == "clear-data") { send_html(clear_data_html(&app->config_)); return; }
    if (host == "about") {
        // Engine and toolkit versions are asked for at run time; a missing function leaves the detail out.
        auto version = [](const std::string& name, const std::string& library) -> std::string {
            std::string out;
            for (const char* part : {"major", "minor", "micro"}) {
                const auto f = reinterpret_cast<guint (*)()>(dlsym(RTLD_DEFAULT, (library + "_get_" + part + "_version").c_str()));
                if (!f) return "";
                out += (out.empty() ? name + " " : std::string(".")) + std::to_string(f());
            }
            return out;
        };
        int extensions_on = 0;
        for (const auto& e : app->extensions_.all()) extensions_on += e.enabled ? 1 : 0;
        send_html(about_page_html(collect(app->config_, extensions_on, version("WebKitGTK", "webkit"),
                                          version("GTK", "gtk"), gdk_display_type()), app->config_));
        return;
    }
    if (host == "recently-closed") { send_html(recently_closed_html(g_closed_tabs.to_json(), 0, &app->config_)); return; }
    if (host == "market") { send_html(build_market_page_html(app->config_)); return; }
    if (host == "forum") { send_html(build_forum_page_html(app->config_, app->account_)); return; }
    if (host == "act") {
        // Page actions routed around the message bridge (page_actions.hpp); token-checked like the bridge.
        const page_actions::ActRequest act = page_actions::parse_act(uri, app->config_.bridge_token);
        BrowserTab* sender = nullptr;
        WebKitWebView* req_view = webkit_uri_scheme_request_get_web_view(request);
        for (auto& t : app->tabs_) if (t->web_view == req_view) { sender = t.get(); break; }
        bool replay = false;
        for (const auto& n : app->recent_act_nonces_) if (!act.nonce.empty() && n == act.nonce) replay = true;
        // [fix4] 2: start-page switches (hide tips, hide a card) are applied BEFORE the answer: the answer sends the page back at
        // once, and the idle callback below ran after that reload, so the page came back built from the old config.
        bool applied_early = false;
        if (act.ok && sender && !replay && ui_fix4::act_applies_before_answer(act.messages)) {
            if (!act.nonce.empty()) {
                app->recent_act_nonces_.push_back(act.nonce);
                if (app->recent_act_nonces_.size() > 64) app->recent_act_nonces_.pop_front();
            }
            const std::string early_prefix = "@internal:" + app->config_.bridge_token + ":";
            for (const auto& m : act.messages) {
                if (!app->tab_alive(sender)) break;
                handle_page_message(app, sender, act.back, early_prefix + m);
            }
            applied_early = true;
        }
        // Answer first: an action may rebuild or close the view that owns this request.
        finish_scheme_with_string(request, page_actions::return_page(act.back), html_mime);
        if (act.ok && sender && !replay && !applied_early) {
            if (!act.nonce.empty()) {
                app->recent_act_nonces_.push_back(act.nonce);
                if (app->recent_act_nonces_.size() > 64) app->recent_act_nonces_.pop_front();
            }
            struct Pending { BrowserApp* app; BrowserTab* tab; std::string back; std::vector<std::string> messages; };
            auto* pending = new Pending{app, sender, act.back, {}};
            const std::string prefix = "@internal:" + app->config_.bridge_token + ":";
            for (const auto& m : act.messages) pending->messages.push_back(prefix + m);
            g_idle_add(+[](gpointer d) -> gboolean {
                std::unique_ptr<Pending> p(static_cast<Pending*>(d));
                if (!app_alive_flag() || !app_alive_flag()->load()) return 0;
                for (const auto& m : p->messages) {
                    if (!p->app->tab_alive(p->tab)) break;
                    handle_page_message(p->app, p->tab, p->back, m);
                }
                return 0;
            }, pending);
        }
        return;
    }
    if (host == "tor-blocked") {
        send_html(build_tor_blocked_page_html(app->config_)); return;
    }
    if (host == "home" || host.empty()) {
        const EngagementStats eng_stats = engagement_open_home(app->config_);
        const std::set<std::string> icon_hosts = app->bookmark_icon_hosts();
        // Browsers to offer on the start page's import card. detect_profiles() scans the disk and the start page is built for
        // every new tab, so the names are kept for 60 seconds (UI thread only). Nothing is scanned when the card is hidden.
        static std::vector<std::string> home_import_names;
        static std::chrono::steady_clock::time_point home_import_at{};
        static bool home_import_known = false;
        const std::vector<std::string>* import_names = nullptr;
        if (!app->config_.is_home_card_hidden("import")) {
            const auto now = std::chrono::steady_clock::now();
            if (!home_import_known || now - home_import_at > std::chrono::seconds(60)) {
                home_import_names = ui_data::import_browser_names(data_import::detect_profiles());
                home_import_at = now;
                home_import_known = true;
            }
            if (!home_import_names.empty()) import_names = &home_import_names;
        }
        std::string html = build_home_page_html(app->bookmarks_, app->config_, &app->privacy_, app->account_, &app->extensions_.all(), &eng_stats, &icon_hosts, import_names);
        send_html(html);
        return;
    }
    if (host == "logo") {
        fs::path exe = platform::executable_dir();
        for (const fs::path& p : {
                 exe / "assets/perow-mark.svg",
                 fs::path("assets/perow-mark.svg"),
                 exe / "assets/perow.svg",
                 fs::path("assets/perow.svg")}) {
            std::error_code ec;
            if (fs::exists(p, ec)) {
                std::ifstream in(p, std::ios::binary);
                std::ostringstream ss; ss << in.rdbuf();
                finish_scheme_with_string(request, ss.str(), "image/svg+xml");
                return;
            }
        }
        finish_scheme_with_string(request, "", "image/svg+xml");
        return;
    }
    if (host == "favicon") {
        // perow://favicon/?host=<host>: the cached icon of a bookmarked site, for built-in pages only. Anything
        // that is not a plain host name, or has no icon, is an error, so the page's <img onerror> shows the letter.
        auto fail = [&]() {
            webkit_uri_scheme_request_finish_error(request, g_error_new_literal(g_quark_from_static_string("horeyeus-favicon"), 404, "no icon"));
        };
        WebKitWebView* from = webkit_uri_scheme_request_get_web_view(request);
        const gchar* from_uri = from ? webkit_web_view_get_uri(from) : nullptr;
        if (!from_uri || std::string(from_uri).rfind("perow://", 0) != 0) { fail(); return; }
        std::string want;
        const size_t qpos = uri.find("?host=");
        if (qpos != std::string::npos) {
            want = uri.substr(qpos + 6);
            want = want.substr(0, want.find_first_of("&#"));
        }
        std::string png;
        if (!favicon_cache::valid_host(want) || !favicon_cache::read(app->bookmark_icon_root(), want, png)) { fail(); return; }
        finish_scheme_with_string(request, png, "image/png");
        return;
    }
    if (host == "creator") {
        finish_scheme_with_string(request, build_creator_arch_svg(app->config_.palette().fg), "image/svg+xml");
        return;
    }
    if (host == "bookmarks") {
        const std::set<std::string> icon_hosts = app->bookmark_icon_hosts();
        // [data] A58/B99: the BookmarkManager overload fills folders and the duplicate groups (find_duplicate_bookmarks).
        send_html(build_bookmarks_page_html(app->bookmarks_, app->config_, &icon_hosts));
        return;
    }
    if (host == "reading") {
        send_html(build_reading_page_html(app->reading_, app->config_));
        return;
    }
    if (host == "downloads") {
        send_html(build_downloads_page_html(app->downloads_, app->config_,
                                            app->config_.download_folder(platform::downloads_dir()).string(), &g_download_live));
        return;
    }
    if (host == "history") {
        {
            const auto& urls = app->privacy_.history();
            std::vector<HistoryEntry> entries;
            entries.reserve(urls.size());
            for (size_t i = 0; i < urls.size(); ++i) entries.push_back({urls[i], app->privacy_.history_time(i), g_history_titles.get(urls[i])});  // [fix4] 3: title from memory
            const long long now = static_cast<long long>(std::time(nullptr));
            send_html(build_history_page_dated_html(entries, app->config_, now, history_local_utc_offset_sec(now)));
        }
        return;
    }
    if (host == "account") {
        send_html(build_account_page_html(app->account_, app->config_));
        return;
    }
    if (host == "passkeys") {
        std::string err;
        std::vector<passkeys::PasskeyEntry> entries;
        if (app->passkeys_) entries = app->passkeys_->list(&err);
        else err = "PEROW Passkeys is not available.";
        send_html(build_passkeys_page_html(entries, app->config_, err));
        return;
    }
    if (host == "ai") {
        send_html(build_ai_page_html(app->config_, ai_panel::wants_panel_layout(uri)));
        return;
    }
    if (host == "passwords") {
        std::vector<VaultEntry> entries;
        std::string err;
        const bool unlocked = app->vault_ && app->vault_->unlocked();
        if (unlocked && !app->vault_->load(entries)) err = "Could not read the vault file.";
        // [data] A34/A38: reused/weak flags by entry id only (computed locally, nothing leaves the process).
        PasswordHealth health;
        if (unlocked && err.empty()) {
            const VaultHealth vh = vault_health(entries);
            health.reused = vh.reused_ids;
            health.weak = vh.weak_ids;
        }
        send_html(build_passwords_page_html(app->vault_ && app->vault_->exists(), unlocked, entries, app->config_, err,
                                            (unlocked && err.empty()) ? &health : nullptr, app->config_.autofill_profile));
        Vault::wipe(entries);
        return;
    }
    if (host == "import") {
        const bool unlocked = app->vault_ && app->vault_->unlocked();
        std::string status;
        status.swap(pending_import_status());  // shown once, then cleared
        send_html(build_import_page_html(data_import::detect_profiles(), app->config_,
                                         /*vault_available=*/true, unlocked, status));
        return;
    }
    if (host == "notes") {
        ai::notes_page_opened();  // the page now holds everything the companion wrote so far
        send_html(build_notes_page_html(app->config_));
        return;
    }
    if (host == "onboarding") {
        // The first-run tour, always available (Settings and the start page link here).
        // [data] B59: offer the "Bring your bookmarks" step when another browser's profile was found.
        const std::vector<std::string> import_browsers = ui_data::import_browser_names(data_import::detect_profiles());
        send_html(build_onboarding_page_html(app->config_, import_browsers.empty() ? nullptr : &import_browsers));
        return;
    }
    if (host == "reskins") {
        // [data] B59: the first-run page offers the import step too.
        const bool first_run_page = !app->config_.beta.prompted;
        const std::vector<std::string> import_browsers = first_run_page ? ui_data::import_browser_names(data_import::detect_profiles()) : std::vector<std::string>();
        send_html(build_reskins_page_html(app->config_, first_run_page, import_browsers.empty() ? nullptr : &import_browsers));
        return;
    }
    if (host == "settings" || host == "extensions") {
        std::string tab = (host == "extensions") ? "extensions" : "general";
        // ?tab=<id>: the settings page maps old ids to its sections (themes/reskins/corners -> appearance,
        // site-modes/security -> privacy, tabs -> browsing); unknown ids keep the default.
        const size_t tp = uri.find("tab=");
        if (tp != std::string::npos) {
            size_t te = tp + 4;
            while (te < uri.size() && (std::islower(static_cast<unsigned char>(uri[te])) || uri[te] == '-')) ++te;
            const std::string id = uri.substr(tp + 4, te - tp - 4);
            for (const char* known : {"general", "appearance", "browsing", "privacy", "account", "extensions", "advanced", "shortcuts",
                                      "themes", "reskins", "corners", "site-modes", "security", "tabs", "beta"}) {
                if (id == known) { tab = id; break; }
            }
        }
        std::vector<SettingsKeywordRow> keyword_rows;  // empty = the page lists the built-in keywords
        if (!app->config_.search_keywords.empty())
            for (const auto& k : parse_keywords(app->config_.search_keywords)) keyword_rows.push_back({k.key, k.name, k.url_template});
        send_html(build_settings_page_html(app->config_, app->extensions_, tab, &app->privacy_, app->account_, true,
                                      keyword_rows.empty() ? nullptr : &keyword_rows));
        return;
    }
    send_html(build_load_error_page_html(app->config_, uri, "not known: there is no such PEROW page"));
}

} // namespace horeyeus
